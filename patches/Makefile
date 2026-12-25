TARGET = patches.elf

CC      ?= clang
LD      ?= ld.lld

CFLAGS   := -target mips -mips2 -mabi=32 -O2 -G0 -mno-abicalls -mno-odd-spreg -mno-check-zero-division \
			-fomit-frame-pointer -ffast-math -fno-unsafe-math-optimizations -fno-builtin-memset \
			-Wall -Wextra -Wno-incompatible-library-redeclaration -Wno-unused-parameter -Wno-unknown-pragmas -Wno-unused-variable -Wno-missing-braces -Wno-unsupported-floating-point-opt
OOT_DEFINES := -DOOT_VERSION=GC_EU_MQ_DBG -DOOT_REVISION=15 -DOOT_REGION=REGION_EU -DPLATFORM_N64=0 -DPLATFORM_GC=1 -DPLATFORM_IQUE=0 \
			-DLIBULTRA_VERSION=LIBULTRA_VERSION_L -DLIBULTRA_PATCH=0 -DDEBUG_FEATURES=1 -DF3DEX_GBI_2 -DNON_MATCHING
CPPFLAGS := -nostdinc -D_LANGUAGE_C -DMIPS $(OOT_DEFINES) -I ../lib/oot/include -I ../lib/oot/include/libc -I ../lib/oot/src -I ../lib/rt64/include -I ../build/gen
LDFLAGS  := -nostdlib -T patches.ld -T syms.ld -Map patches.map --unresolved-symbols=ignore-all --emit-relocs

C_SRCS := $(wildcard *.c)
C_OBJS := $(C_SRCS:.c=.o)
C_DEPS := $(C_SRCS:.c=.d)

$(TARGET): $(C_OBJS) patches.ld syms.ld
	"$(LD)" $(C_OBJS) $(LDFLAGS) -o $@

item_drops.o: $(wildcard ../build/gen/item_drop_models.h)

$(C_OBJS): %.o : %.c
	"$(CC)" $(CFLAGS) $(CPPFLAGS) $< -MMD -MF $(@:.o=.d) -c -o $@

clean:
	rm -rf $(C_OBJS) $(TARGET) $(C_DEPS)

-include $(C_DEPS)

.PHONY: clean
