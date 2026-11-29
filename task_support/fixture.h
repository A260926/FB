#ifndef ENVELOPE_FIXTURE_H
#define ENVELOPE_FIXTURE_H
#define AL_ALEXT_PROTOTYPES
#include <AL/al.h>
#include <AL/alc.h>
#include <AL/alext.h>
#ifdef __cplusplus
extern "C" {
#endif
struct fixture { ALCdevice*device; ALCcontext*context; ALuint source,buffers[3]; };
int fixture_open(struct fixture*);
void fixture_close(struct fixture*);
#ifdef __cplusplus
}
#endif
#endif
