#pragma once
#include <cstdint>
struct esp_timer_create_args_t { void (*callback)(void*); void* arg; int dispatch_method; const char* name; };
typedef struct EspTimer* esp_timer_handle_t;
int esp_timer_create(const esp_timer_create_args_t* args, esp_timer_handle_t* h);
int esp_timer_start_periodic(esp_timer_handle_t h, uint64_t mikrosekunden);
