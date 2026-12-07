#!/usr/bin/env python3
"""Generates src/ym2612_060.S: YM2612 (GME/Gens) channel loops for the MC68060.

Same arithmetic as ym2612_update_chan<algo, 0, plain> in vendor/gme/Ym2612_Emu.cpp
(no LFO). The instructions of one sample are written once in dependency form and
then ordered by a list scheduler using the 68060 rules that matter here:
  - two instructions per clock when independent (one data-cache access per clock,
    a conservative assumption),
  - a register produced by an instruction and used for address generation by a
    later one costs a 2-clock stall unless 2 clocks separate them (change/use),
  - flags: compare and branch stay together.
Registers: d0-d3 phases (S0,S1,S2,S3), d4-d7 data temps, a0 SIN_TAB, a1 TL_TAB,
a2 ENV_TAB, a3 output (mono 16-bit accumulator), a4 block, a5/a6 address temps.
SPDX-License-Identifier: LGPL-2.1-or-later (derived from Gens/GME code)
"""
import sys

# ---- block layout (all 32-bit fields; word fields read at +2, big-endian) ----
F = {}
def field(name, n=1):
    F[name] = field.off; field.off += 4 * n
field.off = 0
for n in ('E', 'Einc', 'Ecmp', 'att', 'am', 'xr', 'mx', 'step', 'P'):
    field(n, 4)
for n in ('o0', 'o1', 'fb', 'cnt', 'mL', 'mR'):
    field(n)
field('slot', 4)
for n in ('sin', 'tl', 'env', 'acc'):
    field(n)
def off(name, k=0, word=False):
    return F[name] + 4 * k + (2 if word else 0)

PH = ['%d0', '%d1', '%d2', '%d3']          # phases by operator S0..S3
DT = ['%d4', '%d5', '%d6', '%d7']          # data temps
AT = ['%a5', '%a6']                        # address temps

class Ins:
    def __init__(s, text, dst=None, src=(), ag=(), mr=(), mw=(), branch=None, mul=False):
        s.text, s.dst, s.src, s.ag, s.mr, s.mw = text, dst, list(src), list(ag), list(mr), list(mw)
        s.branch = branch
        s.mul = mul       # MULS: primary pipe only, result after 2 clocks
        s.mem = bool(mr or mw)

class Prog:
    def __init__(s): s.ins = []
    def add(s, *a, **k):
        i = Ins(*a, **k); s.ins.append(i); return i

def build(algo, plain, center):
    """One sample of ym2612_update_chan<algo, 0, plain>, registers fixed by hand.
    The scheduler only reorders; register reuse becomes ordinary dependencies."""
    p = Prog()
    B = '%a4'
    def M(name, k=0, word=False): return '%d(%s)' % (off(name, k, word), B)

    def env(k, t, x):
        # envelope term of operator k -> word in t (plain) or x (SSG)
        p.add('move.l %s,{d}' % M('E', k), dst=t, mr=['E%d' % k])
        p.add('swap {d}', dst=t, src=[t])
        p.add('move.w (%%a2,{s0}.w*2),{d}', dst=t, src=[t], ag=[t])
        p.add('add.w %s,{d}' % M('att', k, True), dst=t, src=[t], mr=['att%d' % k])
        if plain:
            return t
        # en = ((temp ^ xor) + am) & (temp < env_max ? -1 : 0), temp = ENV + TLL
        p.add('move.w %s,{d}' % M('xr', k, True), dst=x, mr=['xr%d' % k])
        p.add('eor.w {s0},{d}', dst=x, src=[t, x])
        p.add('add.w %s,{d}' % M('am', k, True), dst=x, src=[x], mr=['am%d' % k])
        p.add('cmp.w %s,{d}\n\tslt {d}' % M('mx', k, True), dst=t, src=[t], mr=['mx%d' % k])
        p.add('ext.w {d}', dst=t, src=[t])
        p.add('and.w {s0},{d}', dst=x, src=[t, x])
        return x

    def op(k, v, t, x):
        # v: phase + modulation (32-bit); result TL output in v. t/x: env temps
        e = env(k, t, x)
        p.add('asr.l #8,{d}', dst=v, src=[v])
        p.add('asr.l #6,{d}', dst=v, src=[v])
        p.add('and.w #4095,{d}', dst=v, src=[v])
        p.add('move.w (%%a0,{s0}.w*2),{d}', dst=v, src=[v], ag=[v])
        p.add('add.w {s0},{d}', dst=v, src=[e, v])
        p.add('move.l (%%a1,{s0}.w*4),{d}', dst=v, src=[v], ag=[v])

    def phase(k, v):
        p.add('move.l %s,{d}' % PH[k], dst=v, src=[PH[k]])

    def plus(v, x):
        p.add('add.l {s0},{d}', dst=v, src=[x, v])

    Q = '%a5'            # previous slot-0 output (CH_S0_OUT_1 of this sample)
    # feedback chain: d6 value, d7 count/env, d5 SSG temp
    p.add('movea.l %s,{d}' % M('o0'), dst=Q, mr=['o0'])
    p.add('move.l %s,{d}' % M('o1'), dst='%d6', mr=['o1'])
    p.add('add.l {s0},{d}', dst='%d6', src=[Q, '%d6'])
    p.add('move.l %s,{d}' % M('fb'), dst='%d7', mr=['fb'])
    p.add('asr.l {s0},{d}', dst='%d6', src=['%d7', '%d6'])
    plus('%d6', PH[0])
    p.add('move.l {s0},%s' % M('o1'), src=[Q], mw=['o1'])
    op(0, '%d6', '%d7', '%d5')
    p.add('move.l {s0},%s' % M('o0'), src=['%d6'], mw=['o0'])

    # main chain: d4 value, d5 env, d7 SSG temp; second branch d6 (env d7, SSG d5)
    T, U = '%d4', '%d6'
    if algo == 0:
        phase(1, T); plus(T, Q); op(1, T, '%d5', '%d7')
        plus(T, PH[2]); op(2, T, '%d5', '%d7')
        plus(T, PH[3]); op(3, T, '%d5', '%d7')
    elif algo == 1:
        phase(1, T); op(1, T, '%d5', '%d7'); plus(T, Q); plus(T, PH[2]); op(2, T, '%d5', '%d7')
        plus(T, PH[3]); op(3, T, '%d5', '%d7')
    elif algo == 2:
        phase(1, T); op(1, T, '%d5', '%d7'); plus(T, PH[2]); op(2, T, '%d5', '%d7')
        plus(T, Q); plus(T, PH[3]); op(3, T, '%d5', '%d7')
    elif algo == 3:
        phase(1, T); plus(T, Q); op(1, T, '%d5', '%d7')
        phase(2, U); op(2, U, '%d7', '%d5')
        plus(T, U); plus(T, PH[3]); op(3, T, '%d5', '%d7')
    elif algo == 4:
        phase(2, T); op(2, T, '%d5', '%d7'); plus(T, PH[3]); op(3, T, '%d5', '%d7')
        phase(1, U); plus(U, Q); op(1, U, '%d7', '%d5')
        plus(T, U)
    elif algo == 5:
        phase(3, T); plus(T, Q); op(3, T, '%d5', '%d7')
        phase(1, U); plus(U, Q); op(1, U, '%d7', '%d5'); plus(T, U)
        phase(2, U); plus(U, Q); op(2, U, '%d7', '%d5'); plus(T, U)
    elif algo == 6:
        phase(3, T); op(3, T, '%d5', '%d7')
        phase(1, U); plus(U, Q); op(1, U, '%d7', '%d5'); plus(T, U)
        phase(2, U); op(2, U, '%d7', '%d5'); plus(T, U)
    else:
        phase(3, T); op(3, T, '%d5', '%d7')
        phase(1, U); op(1, U, '%d7', '%d5'); plus(T, U)
        phase(2, U); op(2, U, '%d7', '%d5'); plus(T, U)
        plus(T, Q)

    # output: (CH_OUTd >> 16) & LEFT / RIGHT added to the stereo buffer
    p.add('swap {d}', dst=T, src=[T])
    if center:
        p.add('add.w {s0},(%a3)+', src=[T], mw=['acc'], dst='%a3')
        p.add('add.w {s0},(%a3)+', src=[T], mw=['acc'], dst='%a3')
    else:
        p.add('move.w {s0},{d}', dst='%d5', src=[T])
        p.add('and.w %s,{d}' % M('mL', 0, True), dst=T, src=[T], mr=['mL'])
        p.add('add.w {s0},(%a3)+', src=[T], mw=['acc'], dst='%a3')
        p.add('and.w %s,{d}' % M('mR', 0, True), dst='%d5', src=['%d5'], mr=['mR'])
        p.add('add.w {s0},(%a3)+', src=['%d5'], mw=['acc'], dst='%a3')

    for k in range(4):
        p.add('add.l %s,{d}' % M('step', k), dst=PH[k], src=[PH[k]], mr=['step%d' % k])

    # envelopes: Ecnt += Einc; if (Ecnt >= Ecmp) update_envelope_()
    for k in range(4):
        a = '%a6' if k % 2 == 0 else Q
        p.add('movea.l %s,{d}' % M('E', k), dst=a, mr=['E%d' % k])
        p.add('adda.l %s,{d}' % M('Einc', k), dst=a, src=[a], mr=['Einc%d' % k])
        p.add('move.l {s0},%s' % M('E', k), src=[a], mw=['E%d' % k])
        p.add('cmpa.l %s,{s0}\n\tbge.w .Lev%d_%%LBL' % (M('Ecmp', k), k), src=[a], mr=['Ecmp%d' % k],
              branch=k, mw=['E%d' % k, 'Einc%d' % k, 'Ecmp%d' % k, 'xr%d' % k, 'mx%d' % k])
    return p

def deps(p):
    ins = p.ins; n = len(ins)
    preds = [dict() for _ in range(n)]
    def need(i, j, d):
        if j != i: preds[i][j] = max(preds[i].get(j, -1), d)
    last_w = {}; reads = {}; mlast_w = {}; mreads = {}
    last_branch = None
    for i, x in enumerate(ins):
        for r in x.src:
            if r in last_w:
                need(i, last_w[r], 3 if r in x.ag else (2 if ins[last_w[r]].mul else 1))
        for r in x.ag:
            if r in last_w: need(i, last_w[r], 3)
        for m in x.mr:
            if m in mlast_w: need(i, mlast_w[m], 1)
        for m in x.mw:
            if m in mlast_w: need(i, mlast_w[m], 1)
            for j in mreads.get(m, []): need(i, j, 0)
        if x.dst is not None:
            if x.dst in last_w: need(i, last_w[x.dst], 1)
            for j in reads.get(x.dst, []): need(i, j, 0)
        if x.branch is not None:
            if last_branch is not None: need(i, last_branch, 1)
            last_branch = i
        for r in set(x.src + x.ag): reads.setdefault(r, []).append(i)
        for m in x.mr: mreads.setdefault(m, []).append(i)
        if x.dst is not None: last_w[x.dst] = i; reads[x.dst] = []
        for m in x.mw: mlast_w[m] = i; mreads[m] = []
    return preds

def schedule(p, reorder=True):
    ins = p.ins; n = len(ins)
    preds = deps(p)
    succ = [[] for _ in range(n)]
    for i in range(n):
        for j, d in preds[i].items(): succ[j].append((i, d))
    prio = [0] * n
    for i in reversed(range(n)):
        prio[i] = max([prio[s] + max(d, 1) for s, d in succ[i]] + [1])
    issued = [None] * n; order = []; cycle = 0
    remaining = list(range(n))
    while remaining:
        slots = 0; memused = False; this = []
        cands = sorted(remaining, key=lambda i: (-prio[i], i)) if reorder else list(remaining)
        for i in cands:
            if slots == 2: break
            x = ins[i]
            ok = all(issued[j] is not None and issued[j] + d <= cycle and not (d >= 1 and issued[j] == cycle)
                     for j, d in preds[i].items())
            if not ok:
                if not reorder: break
                continue
            if x.mem and memused:
                if not reorder: break
                continue
            if x.branch is not None and this:
                if not reorder: break
                continue
            if x.mul and this:          # MULS issues in the primary pipe
                if not reorder: break
                continue
            issued[i] = cycle; remaining.remove(i); this.append(i); order.append(i)
            slots += 1; memused = memused or x.mem
            if x.branch is not None: slots = 2
        cycle += 1
        if cycle > 10000: raise SystemExit('schedule stuck')
    return order, cycle

def emit(p, order, label):
    out = []
    for i in order:
        x = p.ins[i]; t = x.text
        if x.dst is not None: t = t.replace('{d}', x.dst)
        srcs = [r for r in x.src if r != x.dst] or x.src
        if '{s0}' in t: t = t.replace('{s0}', srcs[0])
        out.append('\t' + t.replace('%LBL', label).replace('%%', '%'))
    return out

def build_fir(width):
    # one output of Fir_Resampler<width>::read: l = sum imp[j]*in[2j], r = sum imp[j]*in[2j+1]
    p = Prog()
    p.add('moveq #0,{d}', dst='%d6')
    p.add('moveq #0,{d}', dst='%d7')
    regs = [('%d0', '%d1'), ('%d2', '%d3'), ('%d4', '%d5')]
    for j in range(width):
        t, x = regs[j % 3]
        p.add('move.w %d(%%a1),{d}' % (2 * j), dst=t)
        p.add('move.w {s0},{d}' % (), dst=x, src=[t])
        p.add('muls.w %d(%%a0),{d}' % (4 * j), dst=t, src=[t], mr=['in'], mul=True)
        p.add('add.l {s0},{d}', dst='%d6', src=[t, '%d6'])
        p.add('muls.w %d(%%a0),{d}' % (4 * j + 2), dst=x, src=[x], mr=['in'], mul=True)
        p.add('add.l {s0},{d}', dst='%d7', src=[x, '%d7'])
    return p

FIR_FIELDS = ['in', 'end', 'out', 'count', 'imp', 'remain', 'skip', 'step', 'imp0', 'skip_bits', 'res']
def foff(n): return 4 * FIR_FIELDS.index(n)

def fir_asm(width):
    p = build_fir(width)
    _, cyc0 = schedule(p, reorder=False)
    order, cyc = schedule(p)
    lbl = 'f%d' % width
    name = 'md_fir060_w%d' % width
    L = ['', '\t.even', '\t.globl SYM(%s)' % name, 'SYM(%s):' % name,
         '\tmovem.l %d2-%d7/%a2-%a4,-(%sp)',
         '\tmovea.l 40(%sp),%a4',
         '\tmovea.l %d(%%a4),%%a0' % foff('in'),
         '\tmovea.l %d(%%a4),%%a2' % foff('end'),
         '\tmovea.l %d(%%a4),%%a3' % foff('out'),
         '\tmovea.l %d(%%a4),%%a1' % foff('imp'),
         '\t.balignw 16,0x4e71',
         '.Lloop_%s:' % lbl,
         '\tsubq.l #1,%d(%%a4)' % foff('count'),
         '\tbmi.w .Ldone_%s' % lbl]
    L += emit(p, order, lbl)
    L += ['\tasr.l #8,%d6', '\tasr.l #8,%d7', '\tasr.l #7,%d6', '\tasr.l #7,%d7',
          '\tmove.w %d6,(%a3)+', '\tmove.w %d7,(%a3)+',
          # in += ((skip & 1) * 2 shorts); skip >>= 1; in += step
          '\tmove.l %d(%%a4),%%d0' % foff('skip'),
          '\tmoveq #1,%d1', '\tand.l %d0,%d1', '\tlsr.l #1,%d0', '\tlsl.l #2,%d1',
          '\tadda.l %d1,%a0', '\tadda.l %d(%%a4),%%a0' % foff('step'),
          '\tlea %d(%%a1),%%a1' % (2 * width),
          '\tsubq.l #1,%d(%%a4)' % foff('remain'),
          '\tbne.s 1f',
          '\tmovea.l %d(%%a4),%%a1' % foff('imp0'),
          '\tmove.l %d(%%a4),%%d0' % foff('skip_bits'),
          '\tmove.l %d(%%a4),%d(%%a4)' % (foff('res'), foff('remain')),
          '1:', '\tmove.l %%d0,%d(%%a4)' % foff('skip'),
          '\tcmpa.l %a2,%a0', '\tbls.w .Lloop_%s' % lbl,
          '.Ldone_%s:' % lbl,
          '\tmove.l %%a0,%d(%%a4)' % foff('in'),
          '\tmove.l %%a3,%d(%%a4)' % foff('out'),
          '\tmove.l %%a1,%d(%%a4)' % foff('imp'),
          '\tmovem.l (%sp)+,%d2-%d7/%a2-%a4', '\trts']
    return L, '%s: %d instructions, %d clocks in source order, %d scheduled (model)' % (name, len(p.ins), cyc0, cyc)

def main():
    lines = ['/* Generated by tools/gen_ym2612_060.py - do not edit.',
             ' * YM2612 (GME/Gens) channel loops without LFO for the MC68060.',
             ' * SPDX-License-Identifier: LGPL-2.1-or-later */',
             '#ifdef __ELF__', '#define SYM(x) x', '#else', '#define SYM(x) _##x', '#endif',
             '\t.text']
    report = []
    for plain, center in ((1, 1), (0, 1), (1, 0), (0, 0)):
        for algo in range(8):
            p = build(algo, plain, center)
            _, cyc0 = schedule(p, reorder=False)
            order, cyc = schedule(p)
            lbl = '%s%s%d' % ('p' if plain else 's', 'c' if center else 'm', algo)
            name = 'md_ym060_' + lbl
            report.append('%s: %d instructions, %d clocks in source order, %d scheduled (model)' % (name, len(p.ins), cyc0, cyc))
            lines += ['', '\t.even', '\t.globl SYM(%s)' % name, 'SYM(%s):' % name,
                      '\tmovem.l %d2-%d7/%a2-%a6,-(%sp)',
                      '\tmovea.l 48(%sp),%a4',
                      '\tmovem.l %d(%%a4),%%d0-%%d3' % off('P'),
                      '\tmovea.l %d(%%a4),%%a0' % off('sin'),
                      '\tmovea.l %d(%%a4),%%a1' % off('tl'),
                      '\tmovea.l %d(%%a4),%%a2' % off('env'),
                      '\tmovea.l %d(%%a4),%%a3' % off('acc'),
                      '\t.balignw 16,0x4e71',
                      '.Lloop_%s:' % lbl]
            lines += emit(p, order, lbl)
            new = []
            for ln in lines:
                new.append(ln)
                if '\tbge.w .Lev' in ln and ln.endswith('_' + lbl):
                    k = ln.split('.Lev')[1].split('_')[0]
                    new.append('.Lret%s_%s:' % (k, lbl))
            lines = new
            lines += ['\tsubq.l #1,%d(%%a4)' % off('cnt'),
                      '\tbne.w .Lloop_%s' % lbl,
                      '\tmovem.l %%d0-%%d3,%d(%%a4)' % off('P'),
                      '\tmove.l %%a3,%d(%%a4)' % off('acc'),
                      '\tmovem.l (%sp)+,%d2-%d7/%a2-%a6',
                      '\trts']
            for k in range(4):
                lines += ['.Lev%d_%s:' % (k, lbl),
                          '\tmovem.l %d0-%d1/%a0-%a1,-(%sp)',
                          '\tpea %d.w' % k,
                          '\tmove.l %a4,-(%sp)',
                          '\tjsr SYM(md_ym060_event)',
                          '\taddq.l #8,%sp',
                          '\tmovem.l (%sp)+,%d0-%d1/%a0-%a1',
                          '\tbra.w .Lret%d_%s' % (k, lbl)]
    for w in (12, 4):
        L, r = fir_asm(w)
        lines += L; report.append(r)
    open(sys.argv[1], 'w').write('\n'.join(lines) + '\n')
    sys.stderr.write('\n'.join(report) + '\n')
    # C header with the block layout
    if len(sys.argv) > 2:
        h = ['/* Generated by tools/gen_ym2612_060.py - block layout for src/ym2612_060.S */',
             '#ifndef YM2612_060_H', '#define YM2612_060_H',
             'struct md_ym060_block {',
             '\tint E [4], Einc [4], Ecmp [4];   /* by operator S0, S1, S2, S3 */',
             '\tint att [4];   /* plain: TLL + am; SSG: TLL */',
             '\tint am [4], xr [4], mx [4];   /* SSG: am, env_xor, min(env_max, 32767) */',
             '\tunsigned step [4];',
             '\tint P [4];     /* phases */',
             '\tint o0, o1, fb, cnt;',
             '\tint mL, mR;   /* LEFT / RIGHT masks (masked variants) */',
             '\tvoid* slot [4];',
             '\tconst short* sin; const int* tl; const short* env; short* acc;   /* acc: stereo */',
             '};',
             'extern "C" {',
             'typedef void (*md_ym060_fn)( md_ym060_block* );']
        for pre in ('pc', 'sc', 'pm', 'sm'):
            for algo in range(8):
                h.append('void md_ym060_%s%d( md_ym060_block* );' % (pre, algo))
        h += ['void md_ym060_event( md_ym060_block*, int k );',
              '/* Fir_Resampler<width>::read inner loop; fields as in the C loop, step in bytes */',
              'struct md_fir060_block { const short* in; const short* end; short* out; int count;',
              '\tconst short* imp; int remain; unsigned skip; int step; const short* imp0;',
              '\tunsigned skip_bits; int res; };',
              'void md_fir060_w12( md_fir060_block* );',
              'void md_fir060_w4( md_fir060_block* );',
              '}', '#endif']
        open(sys.argv[2], 'w').write('\n'.join(h) + '\n')

main()
