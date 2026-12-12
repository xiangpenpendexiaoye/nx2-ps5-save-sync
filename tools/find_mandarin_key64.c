/* Brute-force the Mandarin key in the SteamID64 range used by the editor GUI.
 * gcc -O3 -o /tmp/findkey64 find_mandarin_key64.c
 */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <inttypes.h>

#define ADD  UINT64_C(0x9E3779B97F4A7C15)
#define MUL1 UINT64_C(0xBF58476D1CE4E5B9)
#define MUL2 UINT64_C(0x94D049BB133111EB)
#define SEED_ENC UINT64_C(0x7DA24A9E1479F3D7)
#define BASE UINT64_C(0x0110000100000000)

static const uint8_t X0[8] = {0xbb, 0x39, 0xc8, 0x17, 0x02, 0xd5, 0x49, 0x5b};

static inline uint64_t next_int(uint64_t *s)
{
    *s += ADD;
    uint64_t z = *s;
    z = (z ^ (z >> 30)) * MUL1;
    z = (z ^ (z >> 27)) * MUL2;
    return z ^ (z >> 31);
}

static int matches(uint64_t key, uint64_t sp, const uint8_t *t)
{
    uint64_t st = sp + ~key;
    for (int i = 0; i < 16; ++i) (void)next_int(&st);
    for (int i = 0; i < 8; ++i)
        if ((uint8_t)next_int(&st) != t[i]) return 0;
    return 1;
}

int main(int argc, char **argv)
{
    if (argc < 3) { printf("usage: %s <file> <decrypted_len> [base] [count]\n", argv[0]); return 2; }
    FILE *f = fopen(argv[1], "rb");
    uint8_t head[24];
    if (!f || fread(head, 1, 24, f) != 24) return 2;
    fclose(f);
    uint64_t dec_len = strtoull(argv[2], NULL, 10);
    uint64_t base = argc > 3 ? strtoull(argv[3], NULL, 0) : BASE;
    uint64_t count = argc > 4 ? strtoull(argv[4], NULL, 0) : UINT64_C(0x100000000);
    uint64_t st = SEED_ENC;
    uint64_t n = ((dec_len & 0x3fff) != 0) + (dec_len >> 14);
    for (uint64_t i = 0; i < n; ++i) (void)next_int(&st);
    uint8_t t[8];
    for (int i = 0; i < 8; ++i) t[i] = head[16 + i] ^ X0[i];
    printf("dec_len=%" PRIu64 " sp=0x%" PRIx64 " target=", dec_len, st);
    for (int i = 0; i < 8; ++i) printf("%02x", t[i]);
    printf("\nbase=0x%" PRIx64 " count=0x%" PRIx64 "\n", base, count);

    for (uint64_t i = 0; i < count; ++i) {
        uint64_t key = base + i;
        if (matches(key, st, t)) {
            printf("MATCH key=%" PRIu64 " (0x%" PRIx64 ") offset=0x%" PRIx64 "\n", key, key, i);
            return 0;
        }
        if ((i & 0xffffff) == 0xffffff)
            fprintf(stderr, "\r... 0x%" PRIx64, i);
    }
    fprintf(stderr, "\n");
    printf("no match\n");
    return 1;
}
