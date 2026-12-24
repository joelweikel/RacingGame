#include <coreinit/filesystem.h>
#include <coreinit/mcp.h>
#include <coreinit/thread.h>
#include <coreinit/time.h>
#include <nn/acp/client.h>
#include <nn/acp/title.h>
#include <whb/log.h>
#include <whb/log_console.h>
#include <whb/proc.h>
#include <cstdio>
#include <cstring>

alignas(64) static FSClient client;
alignas(64) static FSCmdBlock block;
alignas(64) static uint8_t buffer[65536];
static uint32_t table[256];

static void checkFile(const char *base, const char *name, uint32_t expected)
{
    char path[320];
    snprintf(path, sizeof(path), "%s/code/%s", base, name);
    FSFileHandle file;
    int status = FSOpenFile(&client, &block, path, "r", &file, FS_ERROR_FLAG_ALL);
    if (status != 0) {
        WHBLogPrintf("  %s open %d", name, status);
        return;
    }
    uint32_t crc = ~0u;
    unsigned size = 0;
    while (size < 16 * 1024 * 1024) {
        status = FSReadFile(&client, &block, buffer, 1, sizeof(buffer), file, 0, FS_ERROR_FLAG_ALL);
        if (status <= 0) break;
        for (int i = 0; i < status; ++i)
            crc = table[(crc ^ buffer[i]) & 255] ^ (crc >> 8);
        size += status;
    }
    FSCloseFile(&client, &block, file, FS_ERROR_FLAG_ALL);
    if (status != 0 && status != FS_STATUS_END)
        WHBLogPrintf("  %s incomplete (%d)", name, status);
    else
        WHBLogPrintf("  %s %u %08x %s", name, size, unsigned(~crc),
                     ~crc == expected ? "MATCH" : "DIFF");
}

static void inspect(int handle, const char *label, uint64_t id, bool canRead)
{
    alignas(64) MCPTitleListType info{};
    alignas(64) static ACPMetaXml meta;
    char path[256]{};
    int result = MCP_GetTitleInfo(handle, id, &info);
    if (result != 0) {
        WHBLogPrintf("%s MCP %d", label, result);
        return;
    }
    int xml = ACPGetTitleMetaXml(id, &meta);
    int usb = ACPGetTitleMetaDirByDevice(id, path, sizeof(path), ACP_DEVICE_TYPE_USB);
    WHBLogPrintf("%s v%u %.10s XML %d USB %d", label, unsigned(info.titleVersion),
                 info.indexedDevice, xml, usb);
    WHBLogPrintf("  App %08x OS %08x", unsigned(info.appType), unsigned(info.osVersion));
    if (!canRead || usb != 0) return;
    char *suffix = strrchr(path, '/');
    if (!suffix || strcmp(suffix, "/meta") != 0) {
        WHBLogPrint("  Unexpected USB path");
        return;
    }
    *suffix = 0;
    // Reference CRC32 values for the three December 2026 WUP builds.
    bool test = id == 0x0005000010524700ULL;
    bool original = !test && info.titleVersion == 0;
    checkFile(path, "app.xml", test ? 0xb3d8e166 : original ? 0xeab209b8 : 0xf636ea32);
    checkFile(path, "cos.xml", original ? 0x7c4630f7 : 0xf1ec49e5);
    checkFile(path, original ? "RacingGame.rpx" : "game.rpx", 0xed21e40b);
}

int main()
{
    WHBProcInit();
    WHBLogConsoleInit();
    WHBLogConsoleSetColor(0x102338ff);
    WHBLogPrint("RacingGame Check 2 - reading files...");
    WHBLogConsoleDraw();
    for (unsigned i = 0; i < 256; ++i) {
        unsigned x = i;
        for (int bit = 0; bit < 8; ++bit) x = (x >> 1) ^ ((x & 1) ? 0xedb88320u : 0);
        table[i] = x;
    }
    int handle = MCP_Open();
    if (handle >= 0) {
        ACPInitialize();
        FSInit();
        FSInitCmdBlock(&block);
        int fs = FSAddClient(&client, FS_ERROR_FLAG_ALL);
        alignas(64) MCPTitleListType os{};
        int rc = MCP_GetTitleInfo(handle, 0x000500101000400aULL, &os);
        WHBLogPrintf("OSv10 MCP %d   FS client %d", rc, fs);
        inspect(handle, "RacingGame", 0x000500001f524700ULL, fs == 0);
        inspect(handle, "Test", 0x0005000010524700ULL, fs == 0);
        if (fs == 0) FSDelClient(&client, FS_ERROR_FLAG_ALL);
        ACPFinalize();
        MCP_Close(handle);
    } else {
        WHBLogPrintf("MCP open failed %d", handle);
    }
    WHBLogPrint("Done. Photograph results. HOME to exit.");
    while (WHBProcIsRunning()) {
        WHBLogConsoleDraw();
        OSSleepTicks(OSMillisecondsToTicks(50));
    }
    WHBLogConsoleFree();
    WHBProcShutdown();
}
