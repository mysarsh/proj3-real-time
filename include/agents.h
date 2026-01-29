#ifndef AGENTS_H //first step we prevent double include
#define AGENTS_H //second step we define header guard macro

#include <pthread.h> //third step we include pthread types because threads use pthread api

void* female_thread_main(void *arg); //fourth step we declare female thread entry function so other files can call it
void* male_thread_main(void *arg); //fifth step we declare male thread entry function so other files can call it
void* baby_thread_main(void *arg); //sixth step we declare baby thread entry function so other files can call it

#endif //seventh step we close the header guard to finish the file
