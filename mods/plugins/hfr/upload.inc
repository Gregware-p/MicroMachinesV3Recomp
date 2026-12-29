// GP0(A0) stores pixels in row order. The cursor names the next pixel.
// A full row can cross the right edge once, including a 1024-pixel row.
static void hd_copy_prefix(uint16_t *dst, const uint16_t *src, unsigned y_mask,
                           unsigned x, unsigned y, unsigned width, unsigned height,
                           unsigned col, unsigned row) {
    if (x >= 1024 || !width || width > 1024 || height > y_mask + 1 ||
        row > height || col >= width) return;
    for (unsigned j = 0; j < height && j <= row; ++j) {
        unsigned count = j < row ? width : col;
        unsigned base = ((y + j) & y_mask) * 1024;
        unsigned first = count < 1024 - x ? count : 1024 - x;
        memcpy(dst + base + x, src + base + x, first * sizeof *dst);
        if (first < count)
            memcpy(dst + base, src + base, (count - first) * sizeof *dst);
    }
}

// Only the GP0 producer accesses this cursor. At this framework revision
// DMA and individual writes count the header before the begin callback.
// Until commit or GP1 abort each GP0 word carries two pixels except for
// the padding half of the final word of an odd-sized transfer.
typedef struct {
    uint64_t start;
    unsigned x, y, width, height;
} HdUpload;

static unsigned hd_upload_words(const HdUpload *upload) {
    return (upload->width * upload->height + 1u) / 2u;
}

static int hd_upload_complete(const HdUpload *upload, uint64_t count) {
    return count - upload->start == hd_upload_words(upload);
}

// Merge only pixels received before the queue was drained. Unsigned
// subtraction also handles a counter wrap inside the payload.
static void hd_merge_upload(const HdUpload *upload, uint64_t count,
                            uint16_t *dst, const uint16_t *src, unsigned y_mask) {
    uint64_t words = count - upload->start;
    if (!words || !upload->width || !upload->height) return;
    unsigned pixels = words >= hd_upload_words(upload)
        ? upload->width * upload->height : (unsigned)words * 2u;
    hd_copy_prefix(dst, src, y_mask, upload->x, upload->y,
                   upload->width, upload->height,
                   pixels % upload->width, pixels / upload->width);
}
