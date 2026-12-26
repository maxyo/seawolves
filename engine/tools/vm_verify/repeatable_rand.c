/* Preloaded by tools/vm_verify/run.py --reference: rand() gives the same numbers in every run and srand() does nothing
   (the engine seeds from the clock in several places), so two engines that run the same scripts draw the same numbers.
   The sequence starts again with every SDL_PumpEvents, so in every frame: how many frames a scene lasts, and so how
   many numbers were drawn before a new game is made, depends on the machine's load. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdlib.h>

#define START 0x9E3779B97F4A7C15ull

static __thread unsigned long long state = START;

void srand(unsigned seed)
{
    (void)seed;
}

int rand(void)
{
    state = state * 6364136223846793005ull + 1442695040888963407ull;
    return (int)((state >> 33) & RAND_MAX);
}

void SDL_PumpEvents(void)
{
    static void (*pump)(void);
    if (!pump)
        pump = (void (*)(void))dlsym(RTLD_NEXT, "SDL_PumpEvents");
    state = START;
    pump();
}
