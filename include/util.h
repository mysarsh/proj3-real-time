#ifndef UTIL_H
#define UTIL_H

#include <stdint.h>
#include <stdlib.h>

// utility functions for clamping values (keeping them within min/max bounds)
// clampi works with integers and with floats
int clampi(int v, int lo, int hi);      // clamp integer value between low and high
float clampf(float v, float lo, float hi); // clamp float value between low and high

// Get absolute value of an integer 
int iabs(int v);

// time related functions
// now_ms() returns the current time in milliseconds since the program started
// sleep_ms() pauses the program for a certain number of milliseconds
uint64_t now_ms(void);
void sleep_ms(int ms);

// random number generator functions 
unsigned int rng_u32(unsigned int *seed); // gives a random 32-bit unsigned integer
float frand01(unsigned int *seed);        // gives a random float between 0.0 and 1.0
int irand_range(unsigned int *seed, int lo, int hi); // gives a random integer between low and high

#endif