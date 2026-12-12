/* Invert the SplitMix64 output mixing to recover the internal state.
 *
 * z = (s ^ (s>>30)) * MUL1 ; w = (z ^ (z>>27)) * MUL2 ; out = w ^ (w>>31)
 * All steps are invertible on 64-bit words.
 */
#include <stdio.h>
#include <stdint.h>
#include <inttypes.h>

#define ADD  UINT64_C(0x9E3779B97F4A7C15)
#define MUL1 UINT64_C(0xBF58476D1CE4E5B9)
#define MUL2 UINT64_C(0x94D049BB133111EB)

static uint64_t inv(uint64_t a) { /* modular inverse mod 2^64 */
    uint64_t x = 1;
    for (int i = 0; i < 6; ++i) x *= 2 - a * x;
    return x;
}
static uint64_t unxorshift(uint64_t v, int shift) {
    uint64_t x = v;
    for (int i = 0; i < 64 / shift + 1; ++i) x = v ^ (x >> shift);
    return x;
}
static uint64_t unmix(uint64_t out) {
    uint64_t w = unxorshift(out, 31);
    uint64_t z = unxorshift(w * inv(MUL2), 27);
    return unxorshift(z * inv(MUL1), 30);
}
static uint64_t mix(uint64_t s) {
    uint64_t z = s;
    z = (z ^ (z >> 30)) * MUL1; z = (z ^ (z >> 27)) * MUL2;
    return z ^ (z >> 31);
}
int main(void) {
    printf("inv(MUL1)=0x%" PRIx64 " inv(MUL2)=0x%" PRIx64 "\n", inv(MUL1), inv(MUL2));
    uint64_t s = 0xDEADBEEF12345678ULL;
    printf("self-test: %s (0x%" PRIx64 " vs 0x%" PRIx64 ")\n",
           unmix(mix(s)) == s ? "OK" : "FAIL", unmix(mix(s)), s);

    /* target mask first byte is 0x27, but only 8 bits of the 64-bit output are
     * known, so try all 2^56 is impossible. However the mask gives us 8 bytes
     * = 8 successive outputs, each 8 known bits. Instead use the first output's
     * low byte plus the structure: brute force the top 56 bits is 2^56 - too big.
     * Print the recovered state for the FULL first output if we assume the
     * remaining 56 bits are zero (just for sanity). */
    uint64_t out0 = 0x27; /* only low byte known */
    printf("unmix(0x27)=0x%" PRIx64 "\n", unmix(out0));
    return 0;
}
