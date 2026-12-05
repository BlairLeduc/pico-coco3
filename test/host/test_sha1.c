/* test_sha1.c — SHA-1, and the image the board looks for by it (sha1.h,
 * coco3_rom_sha1, design.md §6 M5). From pico-coco's test_romset.
 *
 * The digest and roms/README.md's table run everywhere; the owner's
 * image, where test/host/guest3.c finds it, is hashed too, and that
 * check is left out without it.
 */

#include <string.h>

#include "coco3.h"
#include "guest3.h"
#include "sha1.h"
#include "test_util.h"

static void to_hex(const uint8_t *d, char *out) {
    for (unsigned i = 0; i < SHA1_DIGEST_LEN; i++) sprintf(out + 2 * i, "%02x", d[i]);
}

static bool hex_digest_is(const void *msg, size_t len, const char *hex) {
    uint8_t d[SHA1_DIGEST_LEN];
    char got[2 * SHA1_DIGEST_LEN + 1];
    sha1(msg, len, d);
    to_hex(d, got);
    return strcmp(got, hex) == 0;
}

static uint8_t buf[16384];

int main(void) {
    /* pico-atom's cases, which came with sha1.c. */
    CHECK(hex_digest_is("", 0, "da39a3ee5e6b4b0d3255bfef95601890afd80709"), "empty");
    CHECK(hex_digest_is("abc", 3, "a9993e364706816aba3e25717850c26c9cd0d89d"), "abc");
    {
        const char *two = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
        CHECK(hex_digest_is(two, strlen(two), "84983e441c3bd26ebaae4aa1f95129e5e54670f1"),
              "the two-block message");
        for (unsigned i = 0; i < sizeof buf; i++) buf[i] = (uint8_t)(i * 31u + (i >> 8));
        uint8_t one[SHA1_DIGEST_LEN], parts[SHA1_DIGEST_LEN];
        sha1(buf, sizeof buf, one);
        sha1_t s;
        sha1_init(&s);
        for (unsigned off = 0, step = 1; off < sizeof buf; off += step, step = step * 3u % 97u + 1u)
            sha1_update(&s, buf + off, off + step > sizeof buf ? sizeof buf - off : step);
        sha1_final(&s, parts);
        CHECK(memcmp(one, parts, SHA1_DIGEST_LEN) == 0, "streamed digest differs");
    }

    /* The digest the board looks for is roms/README.md's. */
    char hex[2 * SHA1_DIGEST_LEN + 1];
    to_hex(coco3_rom_sha1, hex);
    {
        char path[1024];
        snprintf(path, sizeof path, "%s/roms/README.md", PICO_COCO3_SOURCE_DIR);
        FILE *f = fopen(path, "r");
        CHECK(f != NULL, "cannot open %s", path);
        static char readme[65536];
        size_t n = f ? fread(readme, 1, sizeof readme - 1, f) : 0;
        if (f) fclose(f);
        readme[n] = 0;
        CHECK(strstr(readme, hex) != NULL, "%s is not in roms/README.md", hex);
    }

    /* And the owner's image has it. */
    const char *dir = "";
    const uint8_t *rom = guest3_find_rom(&dir);
    if (rom) {
        uint8_t d[SHA1_DIGEST_LEN];
        sha1(rom, COCO3_ROM_SIZE, d);
        CHECK(memcmp(d, coco3_rom_sha1, sizeof d) == 0, "the image in %s is not %s", dir, hex);
    } else {
        printf("no ROM in %s: its digest not checked\n", dir);
    }
    TEST_DONE();
}
