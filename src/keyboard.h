#ifndef MD_KEYBOARD_H
#define MD_KEYBOARD_H
#include <exec/types.h>
int keyboard_open(void);
int keyboard_stop(void);
ULONG keyboard_signal(void);
void keyboard_close(void);
#endif
