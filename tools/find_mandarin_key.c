/* Brute-force the Mandarin key from the real PRAGMATA NS2 saves.
 *
 * For each candidate key, reproduce mandarin.rs brute_force():
 *   st = state_p + (~key); 16 SplitMix64 steps; take low bytes of next 8 outputs
 *   compare with (encrypted[16..24] XOR expected_x0[0..8])
 *
 * Build: gcc -O3 -o /tmp/findkey find_mandarin_key.c
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <inttypes.h>

#define ADD  UINT64_C(0x9E3779B97F4A7C15)
#define MUL1 UINT64_C(0xBF58476D1CE4E5B9)
#define MUL2 UINT64_C(0x94D049BB133111EB)
#define SEED_ENC UINT64_C(0x7DA24A9E1479F3D7)

static inline uint64_t next_int(uint64_t *state)
{
    *state += ADD;
    uint64_t z = *state;
    z = (z ^ (z >> 30)) * MUL1;
    z = (z ^ (z >> 27)) * MUL2;
    return z ^ (z >> 31);
}

/* 256-bit-ish modpow is only needed for x0; we hardcode the precomputed x0[0..8]
 * from the Python probe (pow(R, 0x14, P) little-endian first 8 bytes). */
static const uint8_t X0[8] = {0xbb, 0x39, 0xc8, 0x17, 0x02, 0xd5, 0x49, 0x5b};

static uint64_t state_after_blocks(uint64_t decrypted_len)
{
    uint64_t n = ((decrypted_len & 0x3fff) != 0) + (decrypted_len >> 14);
    uint64_t st = SEED_ENC;
    for (uint64_t i = 0; i < n; ++i)
        (void)next_int(&st);
    return st;
}

static int matches(uint64_t key, uint64_t sp, const uint8_t *target)
{
    uint64_t st = sp + ~key;
    for (int i = 0; i < 16; ++i)
        (void)next_int(&st);
    for (int i = 0; i < 8; ++i) {
        uint64_t z = next_int(&st);
        if ((uint8_t)z != target[i])
            return 0;
    }
    return 1;
}

int main(int argc, char **argv)
{
    if (argc < 3) {
        printf("usage: %s <file> <decrypted_len> [max_key]\n", argv[0]);
        return 2;
    }
    FILE *f = fopen(argv[1], "rb");
    if (!f) { perror("fopen"); return 2; }
    uint8_t head[24];
    if (fread(head, 1, sizeof(head), f) != sizeof(head)) { fclose(f); return 2; }
    fclose(f);

    uint64_t dec_len = strtoull(argv[2], NULL, 10);
    uint64_t max_key = argc > 3 ? strtoull(argv[3], NULL, 0) : (UINT64_C(1) << 32);
    uint64_t sp = state_after_blocks(dec_len);
    uint8_t target[8];
    for (int i = 0; i < 8; ++i)
        target[i] = head[16 + i] ^ X0[i];
    printf("file=%s dec_len=%" PRIu64 " state_p=0x%" PRIx64 " target=", argv[1], dec_len, sp);
    for (int i = 0; i < 8; ++i) printf("%02x", target[i]);
    printf("\n");

    /* Known constants first. */
    static const uint64_t known[] = {526253637, 3357650, 3208943443ULL, 0, 1,
                                    0xffffffffULL, 0x0110000100000000ULL};
    for (size_t i = 0; i < sizeof(known)/sizeof(known[0]); ++i)
        if (matches(known[i], sp, target)) {
            printf("MATCH known key=%" PRIu64 " (0x%" PRIx64 ")\n", known[i], known[i]);
            return 0;
        }

    for (uint64_t key = 0; key < max_key; ++key) {
        if (matches(key, sp, target)) {
            printf("MATCH key=%" PRIu64 " (0x%" PRIx64 ")\n", key, key);
            return 0;
        }
        if ((key & 0xffffff) == 0xffffff)
            fprintf(stderr, "\r... %" PRIu64 " (0x%" PRIx64 ")", key, key);
    }
    fprintf(stderr, "\n");
    printf("no match in 0..%" PRIu64 "\n", max_key);
    return 1;
}
