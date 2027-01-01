#include "SkyHopper.h"
#include <windows.h>

int WINAPI wWinMain(_In_ HINSTANCE, _In_opt_ HINSTANCE, _In_ LPWSTR, _In_ int) {
    SkyHopper game;
    return ember::run(game, {.title = L"Sky Hopper - Ember engine demo"});
}
