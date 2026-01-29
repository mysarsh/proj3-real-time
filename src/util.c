// This ensures the POSIX functions are properly declared
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

#include "util.h"
#include <time.h>
#include <unistd.h>

// Get the current time in milliseconds
uint64_t now_ms(void) {
    struct timespec ts;  // Struct to hold time information
    clock_gettime(CLOCK_MONOTONIC, &ts);  // Get current monotonic time
    // Convert seconds and nanoseconds to milliseconds
    return (uint64_t)ts.tv_sec * 1000ull + (uint64_t)ts.tv_nsec / 1000000ull;
}

// Pause the program for a certain number of milliseconds
void sleep_ms(int ms) {
    if (ms <= 0) return;  // If 0 or negative, don't sleep
    
    struct timespec ts;
    ts.tv_sec = ms / 1000;                    // convert milliseconds to seconds
    ts.tv_nsec = (ms % 1000) * 1000000L;      // convert remaining milliseconds to nanoseconds
    nanosleep(&ts, NULL);                     // sleep for the specified time
}

// keep an integer value between a minimum and maximum
int clampi(int v, int lo, int hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

// keep a float value between a minimum and maximum
float clampf(float v, float lo, float hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

// Get the absolute value of an integer (remove the negative sign)
int iabs(int v) {
    return v < 0 ? -v : v;
}

// random number generator
unsigned int rng_u32(unsigned int *seed) {
    unsigned int x = *seed;
    if (x == 0u) x = 1u;  // Avoid getting stuck at 0
    
    // Xorshift operations - mix up the bits to create randomness
    x ^= x << 13;  // Shift left 13, XOR with original
    x ^= x >> 17;  // Shift right 17, XOR with result
    x ^= x << 5;   // Shift left 5, XOR with result
    
    *seed = x;  // Update the seed for next time
    return x;   // Return the random number
}

// Generate a random float between 0.0 and 1.0 (inclusive)
float frand01(unsigned int *seed) {
    return (rng_u32(seed) & 0xFFFFFFu) / 16777215.0f;
}

// Generate a random integer between low and high
int irand_range(unsigned int *seed, int lo, int hi) {
    if (hi <= lo) return lo;  // If range is invalid, return the lower bound
    
    // Calculate how many different values are possible in the range
    unsigned int span = (unsigned int)(hi - lo + 1);
    
    // Get a random number and take modulo to fit in the range
    // Then add low to shift into the correct range
    return lo + (int)(rng_u32(seed) % span);
}
