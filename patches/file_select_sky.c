#include "patches.h"

#include "dma.h"
#include "environment.h"
#include "file_select_state.h"
#include "save.h"
#include "skybox.h"

// TML changed the file select sky from night to morning by editing the midnight entry of its sky config. The skybox
// is set up from the normal outdoor config though, which is night at midnight, so file select streams the morning sky
// in over the next few frames, texture first and palette after. That leaves one frame of morning texture with the
// night palette. This loads what file select actually shows right away so there's nothing left to stream.

static void load_sky_palette(SkyboxContext* skyboxCtx, u8 index) {
    u32 size = gNormalSkyFiles[index].palette.vromEnd - gNormalSkyFiles[index].palette.vromStart;
    u8* dest = (u8*)skyboxCtx->palettes;

    if (!((index & 1) ^ ((index & 4) >> 2))) {
        dest += size;
    }
    DMA_REQUEST_SYNC(dest, gNormalSkyFiles[index].palette.vromStart, size, __FILE__, __LINE__);
}

// called right before FileSelect_InitContext's Environment_UpdateSkybox
void Tml_FileSelectSkybox(FileSelectState* this) {
    EnvironmentContext* envCtx = &this->envCtx;
    SkyboxContext* skyboxCtx = &this->skyboxCtx;
    TimeBasedSkyboxEntry* entry;
    u8 index1;
    u8 index2;
    s32 i;

    for (i = 0; i < 9; i++) {
        entry = &gTimeBasedSkyboxConfigs[envCtx->skyboxConfig][i];
        if ((gSaveContext.skyboxTime >= entry->startTime) &&
            ((gSaveContext.skyboxTime < entry->endTime) || (entry->endTime == 0xFFFF))) {
            break;
        }
    }
    if (i == 9) {
        return;
    }

    index1 = entry->skybox1Index;
    index2 = entry->skybox2Index;

    DMA_REQUEST_SYNC(skyboxCtx->staticSegments[0], gNormalSkyFiles[index1].file.vromStart,
                     gNormalSkyFiles[index1].file.vromEnd - gNormalSkyFiles[index1].file.vromStart, __FILE__, __LINE__);
    DMA_REQUEST_SYNC(skyboxCtx->staticSegments[1], gNormalSkyFiles[index2].file.vromStart,
                     gNormalSkyFiles[index2].file.vromEnd - gNormalSkyFiles[index2].file.vromStart, __FILE__, __LINE__);
    load_sky_palette(skyboxCtx, index1);
    load_sky_palette(skyboxCtx, index2);

    envCtx->skybox1Index = index1;
    envCtx->skybox2Index = index2;
}
