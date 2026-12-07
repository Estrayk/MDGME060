/* Minimal host declarations for testing the real AHI transport. */
#ifndef AHI_MOCK_H
#define AHI_MOCK_H
#include <stddef.h>
typedef unsigned int ULONG;
struct MsgPort { unsigned mp_SigBit; };
struct IORequest {
    unsigned io_Command,io_Length,io_Offset,io_Flags;
    int io_Error;
    void *io_Data;
};
struct AHIRequest {
    struct IORequest ahir_Std;
    unsigned ahir_Version,ahir_Frequency,ahir_Type,ahir_Volume,ahir_Position;
    struct AHIRequest *ahir_Link;
};
#define MEMF_PUBLIC 1
#define MEMF_CLEAR 2
#define AHINAME "ahi.device"
#define AHI_DEFAULT_UNIT 0
#define AHIST_S16S 3
#define AHIST_M16S 1
#define AHIST_M8S 0
int audio_mode_stereo(void);
#define CMD_WRITE 3
#define SIGBREAKF_CTRL_C 4096
struct MsgPort *CreateMsgPort(void);
void DeleteMsgPort(struct MsgPort *);
void *CreateIORequest(struct MsgPort *,size_t);
void DeleteIORequest(struct IORequest *);
void *AllocMem(ULONG,unsigned);
void FreeMem(void *,ULONG);
int OpenDevice(const char *,unsigned,struct IORequest *,unsigned);
void CloseDevice(struct IORequest *);
void CopyMem(const void *,void *,size_t);
void SendIO(struct IORequest *);
int CheckIO(struct IORequest *);
void WaitIO(struct IORequest *);
void AbortIO(struct IORequest *);
ULONG Wait(ULONG);
int keyboard_stop(void);
ULONG keyboard_signal(void);
#endif
