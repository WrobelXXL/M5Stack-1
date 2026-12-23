// Angepasst: Das Original wartet bei Speichermangel endlos. Hier kommt NULL zurück,
// damit das Programm eine Meldung zeigen kann.
#include "helix_memory.h"
#include <stdlib.h>

extern "C" {
void* helix_malloc(int size) { return malloc(size); }
void helix_free(void* ptr) { free(ptr); }
}
