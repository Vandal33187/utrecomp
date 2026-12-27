// Runs before one of the game's functions. The names of the functions are in build/gen/ut.syms.toml, most are only known by
// their address.

#define HOOK(function) __attribute__((used, section(".recomp_hook." function)))
#define IMPORT(mod, function) __attribute__((noinline, weak, used, section(".recomp_import." mod))) function { __builtin_trap(); }

IMPORT("*", double recomp_get_config_double(const char* option))

#define rupees (*(volatile short*)0x80149DC4)

HOOK("func_8007A750") void keep_rupees(void) { // called every frame while the HUD is drawn
    rupees = (short)recomp_get_config_double("rupees");
}
