/* SPDX-License-Identifier: MPL-2.0 */
#include <common/framebuffer.h>
#include <stdint.h>
#include <common/devicetree_address.h>
#define __NOLIBBASE__
#include <proto/devicetree.h>

static ULONG cell(const UBYTE* data)
{
    return ((ULONG)data[0] << 24) | ((ULONG)data[1] << 16) | ((ULONG)data[2] << 8) | data[3];
}

static BOOL word(APTR DeviceTreeBase, APTR key, const char* name, ULONG* result)
{
    APTR property = DT_FindProperty(key, (CONST_STRPTR)name);
    if (!property || DT_GetPropLen(property) != 4) { return FALSE; }
    const UBYTE* data = DT_GetPropValue(property);
    if (!data) { return FALSE; }
    *result = cell(data);
    return TRUE;
}

static BOOL text(APTR DeviceTreeBase, APTR key, const char* name, const char* expected)
{
    APTR property = DT_FindProperty(key, (CONST_STRPTR)name);
    if (!property) { return FALSE; }
    ULONG size = DT_GetPropLen(property);
    const UBYTE* data = DT_GetPropValue(property);
    if (!data || !size) { return FALSE; }
    for (ULONG i = 0; i < size; ++i) {
        if (data[i] != (UBYTE)expected[i]) { return FALSE; }
        if (!data[i]) { return i + 1 == size; }
    }
    return FALSE;
}

static BOOL countCells(APTR DeviceTreeBase, APTR key, const char* name, ULONG fallback, ULONG* result)
{
    *result = fallback;
    if (DT_FindProperty(key, (CONST_STRPTR)name) && !word(DeviceTreeBase, key, name, result)) { return FALSE; }
    return *result == 1 || *result == 2;
}

BOOL readFramebuffer(APTR DeviceTreeBase, APTR key, struct FramebufferMode* mode)
{
    if (!DeviceTreeBase || !key || !mode) { return FALSE; }
    APTR chosen = DT_OpenKey((CONST_STRPTR)"/chosen");
    if (!chosen) { return FALSE; }
    BOOL success = FALSE;
    struct FramebufferMode pending = {0};
    if (DT_GetParent(key) != chosen ||
        dtFindCompatible(DeviceTreeBase, key, NULL, "simple-framebuffer") != key) { goto done; }
    APTR root = DT_GetParent(chosen);
    if (!root || !word(DeviceTreeBase, key, "width", &pending.width) ||
        !word(DeviceTreeBase, key, "height", &pending.height) ||
        !word(DeviceTreeBase, key, "stride", &pending.stride)) { goto done; }

    static const struct {
        const char* name;
        enum FramebufferFormat format;
        UBYTE bytes;
    } formats[] = {
        {"r5g6b5", FRAMEBUFFER_RGB565, 2},
        {"x1r5g5b5", FRAMEBUFFER_RGB555, 2},
        {"a1r5g5b5", FRAMEBUFFER_RGB555, 2},
        {"r8g8b8", FRAMEBUFFER_RGB888, 3},
        {"x8r8g8b8", FRAMEBUFFER_XRGB8888, 4},
        {"a8r8g8b8", FRAMEBUFFER_XRGB8888, 4},
        {"a8b8g8r8", FRAMEBUFFER_XBGR8888, 4}
    };
    for (unsigned i = 0; i < sizeof(formats) / sizeof(*formats); ++i) {
        if (text(DeviceTreeBase, key, "format", formats[i].name)) {
            pending.format = formats[i].format;
            pending.pixel_bytes = formats[i].bytes;
            break;
        }
    }
    // The cross-endian guest must not substitute its own byte order for the
    // firmware's pixel layout. The PC exporter marks it explicitly.
    APTR little = DT_FindProperty(key, (CONST_STRPTR)"little-endian");
    APTR big = DT_FindProperty(key, (CONST_STRPTR)"big-endian");
    if (!!little == !!big || DT_GetPropLen(little ? little : big) != 0) { goto done; }
    pending.little_endian = little != NULL;
    ULONG ac, sc;
    if (!countCells(DeviceTreeBase, chosen, "#address-cells", 2, &ac) ||
        !countCells(DeviceTreeBase, chosen, "#size-cells", 1, &sc)) { goto done; }
    APTR reg = DT_FindProperty(key, (CONST_STRPTR)"reg");
    if (!reg || DT_GetPropLen(reg) != (ac + sc) * 4) { goto done; }
    const UBYTE* data = DT_GetPropValue(reg);
    if (!data) { goto done; }
    uint64_t address = cell(data), size = cell(data + ac * 4);
    if (ac == 2) { address = (address << 32) | cell(data + 4); }
    if (sc == 2) { size = (size << 32) | cell(data + ac * 4 + 4); }
    if (!pending.width || !pending.height || !pending.pixel_bytes ||
        (uint64_t)pending.width * pending.pixel_bytes > pending.stride ||
        (uint64_t)pending.stride * pending.height > size || size > UINT32_MAX ||
        !dtTranslateAddress(DeviceTreeBase, root, address, size, &pending.address)) { goto done; }
    pending.size = size;
    *mode = pending;
    success = TRUE;
done:
    DT_CloseKey(chosen);
    return success;
}
