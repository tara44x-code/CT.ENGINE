// CT.ENGINE - TestGame: a tiny "game" with values to change.
// Use it to try CT.ENGINE on a PC or inside Winlator / GameHub before real games.
//   Health  : goes down by 1 every 200 ms (freeze it!)
//   Ammo    : goes down when you press SPACE in the console
//   Money   : 500
//   Speed   : 1.0 (float)
//   Num1    : +10 ammo (acts like a trainer key)
//   Run speed: float behind a pointer chain  [TestGame.exe+data+10] -> +10 -> +C
//
// Options (used by the automated tests):
//   --expect-money N --report FILE   write "OK" to FILE once Money == N (keeps running)
//   --timeout SEC                    quit after SEC seconds
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <conio.h>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

struct Stats {
    char pad[0xC];
    float runSpeed;  // +0xC
};
struct Player {
    char pad[0x10];
    Stats* stats;  // +0x10
};
struct GameData {
    int32_t health;  // +0x0
    int32_t ammo;    // +0x4
    int32_t money;   // +0x8
    float speed;     // +0xC
    Player* player;  // +0x10
};

// Keep the data in its own section so the CT file can use TestGame.exe+offset.
#pragma section(".ctdata", read, write)
__declspec(allocate(".ctdata")) volatile GameData g_data = {100, 30, 500, 1.0f, nullptr};

int main(int argc, char** argv) {
    long long expectMoney = -1;
    int timeout = 0;
    const char* report = nullptr;
    bool reported = false;
    for (int i = 1; i + 1 < argc; i++) {
        if (!strcmp(argv[i], "--expect-money")) expectMoney = atoll(argv[i + 1]);
        if (!strcmp(argv[i], "--timeout")) timeout = atoi(argv[i + 1]);
        if (!strcmp(argv[i], "--report")) report = argv[i + 1];
    }
    Player* p = (Player*)calloc(1, sizeof(Player));
    p->stats = (Stats*)calloc(1, sizeof(Stats));
    p->stats->runSpeed = 2.5f;
    g_data.player = p;

    if (const char* out = getenv("CT_TEST_ENV_OUT")) {  // the launch test checks what a started program receives
        if (FILE* f = fopen(out, "w")) { const char* v = getenv("WINEDLLOVERRIDES"); fprintf(f, "%s", v ? v : ""); fclose(f); }
    }
    SetConsoleOutputCP(CP_UTF8);
    printf("CT.ENGINE TestGame - PID %lu\n", GetCurrentProcessId());
    printf("Open CT.ENGINE, load TestGame.CT and toggle the cheats.\n\n");
    DWORD start = GetTickCount();
    DWORD lastPrint = 0;
    for (;;) {
        for (int t = 0; t < 4; t++) {  // check keys often, a key press is short
            Sleep(50);
            bool n = (GetAsyncKeyState(VK_NUMPAD1) & 0x8000) != 0;
            static bool was = false;
            if (n && !was) { g_data.ammo = g_data.ammo + 10; printf("Num1: +10 ammo\n"); }
            was = n;
        }
        if (g_data.health > 0) g_data.health = g_data.health - 1;
        else g_data.health = 100;
        if (_kbhit() && _getch() == ' ' && g_data.ammo > 0) g_data.ammo = g_data.ammo - 1;
        DWORD now = GetTickCount();
        if (now - lastPrint >= 1000) {
            printf("Health=%3d  Ammo=%2d  Money=%-8d  Speed=%.2f  Run=%.2f\n", (int)g_data.health, (int)g_data.ammo, (int)g_data.money, (double)g_data.speed,
                   (double)g_data.player->stats->runSpeed);
            fflush(stdout);
            lastPrint = now;
        }
        if (expectMoney >= 0 && !reported && g_data.money == expectMoney) {
            printf("Money reached %lld - OK\n", expectMoney);
            if (report) {
                FILE* f = fopen(report, "w");
                if (f) { fputs("OK\n", f); fclose(f); }
            }
            reported = true;
        }
        if (timeout > 0 && now - start > (DWORD)timeout * 1000) return 0;
    }
}
