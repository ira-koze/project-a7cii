/*
 * test_provenance_sign_v1.c — Host / WSL2 GCC / QEMU AArch64 / macOS Mach-O Unit Suite
 *                             for Wave 54 Capture Provenance (`provenance_sign_c2_v1`)
 *
 * Verifies:
 *   - FIPS 180-4 SHA-256 & SHA-512 (empty, single-block, multi-block, irregular chunk streaming)
 *   - RFC 8032 Section 7.1 Ed25519 Test Vectors 1, 2, 3 (exact pubkey + 64-byte signature!)
 *   - Strict RFC 8032 rejection: 1-bit tamper (msg/R/S/pk), malleable S >= L, y >= p, x==0 sign==1
 *   - Canonical deterministic claim JSON & sidecar build/parse/verify roundtrip (>4GB u64 sizes!)
 *   - Media/DCF classifiers, unsafe filename rejection, 2-poll stability barrier, fallback RNG mix
 *   - Host-mode `provenance_sign_block.c` lazy worker invariant & all 6 row transitions + putback wipe
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#ifndef HOST_TEST
#define HOST_TEST 1
#endif

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "provenance_sign_block.c"

struct prov_data g_prov_host_data;

static int g_pass = 0;
static int g_fail = 0;

#define CHK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { g_fail++; fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, (msg)); } \
} while (0)

static void unhex(const char *s, uint8_t *out, size_t n) {
    for (size_t i = 0; i < n; ++i) {
        int hi = prov_hex_nibble(s[2 * i]);
        int lo = prov_hex_nibble(s[2 * i + 1]);
        out[i] = (uint8_t)(((hi >= 0 ? hi : 0) << 4) | (lo >= 0 ? lo : 0));
    }
}

static void test_sha256_and_sha512(void) {
    uint8_t got[64], exp[64];

    /* SHA-256("") */
    ed_sha256((const uint8_t *)"", 0u, got);
    unhex("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", exp, 32u);
    CHK(memcmp(got, exp, 32u) == 0, "SHA-256 empty vector");

    /* SHA-256("abc") */
    ed_sha256((const uint8_t *)"abc", 3u, got);
    unhex("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", exp, 32u);
    CHK(memcmp(got, exp, 32u) == 0, "SHA-256 'abc' vector");

    /* SHA-256 2-block NIST vector */
    const char *m2 = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    ed_sha256((const uint8_t *)m2, strlen(m2), got);
    unhex("248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1", exp, 32u);
    CHK(memcmp(got, exp, 32u) == 0, "SHA-256 2-block vector");

    /* Streaming 70 KB buffer across irregular chunks + 16 KB chunks matches one-shot */
    static uint8_t big[70000];
    for (size_t i = 0; i < sizeof(big); ++i) big[i] = (uint8_t)((i * 131u + 17u) & 0xFFu);
    uint8_t h_one[32], h_str[32];
    ed_sha256(big, sizeof(big), h_one);

    ed_sha256_ctx sc;
    ed_sha256_init(&sc);
    static const size_t chunks[] = { 1u, 7u, 63u, 64u, 65u, 127u, 16384u, 16384u, 16384u, 9999u, 65536u };
    size_t pos = 0u;
    for (size_t ci = 0; ci < sizeof(chunks) / sizeof(chunks[0]) && pos < sizeof(big); ++ci) {
        size_t n = chunks[ci];
        if (pos + n > sizeof(big)) n = sizeof(big) - pos;
        ed_sha256_update(&sc, big + pos, n);
        pos += n;
    }
    if (pos < sizeof(big)) ed_sha256_update(&sc, big + pos, sizeof(big) - pos);
    ed_sha256_final(&sc, h_str);
    CHK(memcmp(h_one, h_str, 32u) == 0, "SHA-256 70KB streaming chunk equivalence");

    /* SHA-512("") */
    ed_sha512((const uint8_t *)"", 0u, got);
    unhex("cf83e1357eefb8bdf1542850d66d8007d620e4050b5715dc83f4a921d36ce9ce"
          "47d0d13c5d85f2b0ff8318d2877eec2f63b931bd47417a81a538327af927da3e", exp, 64u);
    CHK(memcmp(got, exp, 64u) == 0, "SHA-512 empty vector");

    /* SHA-512("abc") */
    ed_sha512((const uint8_t *)"abc", 3u, got);
    unhex("ddaf35a193617abacc417349ae20413112e6fa4e89a97ea20a9eeee64b55d39a"
          "2192992a274fc1a836ba3c23a3feebbd454d4423643ce80e2a9ac94fa54ca49f", exp, 64u);
    CHK(memcmp(got, exp, 64u) == 0, "SHA-512 'abc' vector");

    /* SHA-512 2-block NIST vector */
    const char *m512 =
        "abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmnhijklmno"
        "ijklmnopjklmnopqklmnopqrlmnopqrsmnopqrstnopqrstu";
    ed_sha512((const uint8_t *)m512, strlen(m512), got);
    unhex("8e959b75dae313da8cf4f72814fc143f8f7779c6eb9f7fa17299aeadb6889018"
          "501d289e4900f7e4331b99dec4b5433ac7d329eeb6dd26545e96e55b874be909", exp, 64u);
    CHK(memcmp(got, exp, 64u) == 0, "SHA-512 2-block NIST vector");
}

static void check_rfc8032_vec(const char *tag,
                              const char *sk_hex,
                              const char *pk_hex,
                              const char *msg_hex,
                              const char *sig_hex) {
    uint8_t sk[32], exp_pk[32], got_pk[32], exp_sig[64], got_sig[64];
    uint8_t msg[64];
    memset(msg, 0, sizeof(msg));
    size_t mlen = strlen(msg_hex) / 2u;
    unhex(sk_hex, sk, 32u);
    unhex(pk_hex, exp_pk, 32u);
    if (mlen > 0u) unhex(msg_hex, msg, mlen);
    unhex(sig_hex, exp_sig, 64u);

    ed25519_publickey(sk, got_pk);
    CHK(memcmp(got_pk, exp_pk, 32u) == 0, tag);

    ed25519_sign(sk, msg, mlen, got_sig);
    CHK(memcmp(got_sig, exp_sig, 64u) == 0, tag);
    CHK(ed25519_verify(got_pk, msg, mlen, got_sig) == 1, tag);

    /* 1-bit tamper tests on R, S, pk, and msg */
    got_sig[0] ^= 0x01u;
    CHK(ed25519_verify(got_pk, msg, mlen, got_sig) == 0, "reject 1-bit R tamper");
    got_sig[0] ^= 0x01u;

    got_sig[32] ^= 0x80u;
    CHK(ed25519_verify(got_pk, msg, mlen, got_sig) == 0, "reject 1-bit S tamper");
    got_sig[32] ^= 0x80u;

    got_pk[15] ^= 0x04u;
    CHK(ed25519_verify(got_pk, msg, mlen, got_sig) == 0, "reject 1-bit pk tamper");
    got_pk[15] ^= 0x04u;

    if (mlen > 0u) {
        msg[mlen - 1u] ^= 0x01u;
        CHK(ed25519_verify(got_pk, msg, mlen, got_sig) == 0, "reject 1-bit msg tamper");
        msg[mlen - 1u] ^= 0x01u;
    } else {
        uint8_t extra[1] = { 0x00u };
        CHK(ed25519_verify(got_pk, extra, 1u, got_sig) == 0, "reject 1-byte appended msg");
    }
}

static void test_rfc8032_ed25519(void) {
    /* RFC 8032 Section 7.1 TEST 1 (empty message) */
    check_rfc8032_vec(
        "RFC 8032 Section 7.1 TEST 1",
        "9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60",
        "d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a",
        "",
        "e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e06522490155"
        "5fb8821590a33bacc61e39701cf9b46bd25bf5f0595bbe24655141438e7a100b");

    /* RFC 8032 Section 7.1 TEST 2 (1-byte message 0x72) */
    check_rfc8032_vec(
        "RFC 8032 Section 7.1 TEST 2",
        "4ccd089b28ff96da9db6c346ec114e0f5b8a319f35aba624da8cf6ed4fb8a6fb",
        "3d4017c3e843895a92b70aa74d1b7ebc9c982ccf2ec4968cc0cd55f12af4660c",
        "72",
        "92a009a9f0d4cab8720e820b5f642540a2b27b5416503f8fb3762223ebdb69da"
        "085ac1e43e15996e458f3613d0f11d8c387b2eaeb4302aeeb00d291612bb0c00");

    /* RFC 8032 Section 7.1 TEST 3 (2-byte message 0xaf82) */
    check_rfc8032_vec(
        "RFC 8032 Section 7.1 TEST 3",
        "c5aa8df43f9f837bedb7442f31dcb7b166d38535076f094b85ce3a2e0b4458f7",
        "fc51cd8e6218a1a38da47ed00230f0580816ed13ba3303ac5deb911548908025",
        "af82",
        "6291d657deec24024827e69c3abe01a30ce548a284743a445e3680d7db5ac3ac"
        "18ff9b538d16f290ae67f760984dc6594a7c15e9716ed28dc027beceea1ec40a");

    /* Strict RFC 8032 edge-case rejections: S >= L, y >= p, x == 0 with sign == 1 */
    uint8_t sk[32], pk[32], sig[64];
    unhex("9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60", sk, 32u);
    ed25519_publickey(sk, pk);
    ed25519_sign(sk, (const uint8_t *)"hello", 5u, sig);
    CHK(ed25519_verify(pk, (const uint8_t *)"hello", 5u, sig) == 1, "valid baseline verify");

    /* Add L to S -> malleable signature must be rejected! */
    static const uint8_t k_l[32] = {
        0xedu, 0xd3u, 0xf5u, 0x5cu, 0x1au, 0x63u, 0x12u, 0x58u,
        0xd6u, 0x9cu, 0xf7u, 0xa2u, 0xdeu, 0xf9u, 0xdeu, 0x14u,
        0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
        0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x10u
    };
    uint8_t mal_sig[64];
    memcpy(mal_sig, sig, 64u);
    uint32_t carry = 0u;
    for (int i = 0; i < 32; ++i) {
        uint32_t sum = (uint32_t)mal_sig[32 + i] + (uint32_t)k_l[i] + carry;
        mal_sig[32 + i] = (uint8_t)(sum & 0xFFu);
        carry = sum >> 8u;
    }
    CHK(ed25519_verify(pk, (const uint8_t *)"hello", 5u, mal_sig) == 0, "reject malleable S+L >= L");

    /* Exact S == L rejected */
    memcpy(mal_sig + 32, k_l, 32u);
    CHK(ed25519_verify(pk, (const uint8_t *)"hello", 5u, mal_sig) == 0, "reject S == L");

    /* Non-canonical y == p (2^255 - 19) rejected */
    uint8_t bad_pk[32];
    memset(bad_pk, 0xFF, 32u);
    bad_pk[0] = 0xEDu;
    bad_pk[31] = 0x7Fu;
    CHK(ed_y_is_canonical(bad_pk) == 0, "y == p non-canonical");
    CHK(ed25519_verify(bad_pk, (const uint8_t *)"hello", 5u, sig) == 0, "reject y == p pubkey");

    /* Identity point with sign bit 1 (x == 0, sign == 1) rejected per RFC 8032 Sec 5.1.3 */
    memset(bad_pk, 0x00, 32u);
    bad_pk[0] = 0x01u;
    bad_pk[31] = 0x80u;
    ed_gf tmp_pt[4];
    CHK(ed_unpackneg(tmp_pt, bad_pk) != 0, "reject x == 0 with sign == 1");
}

static void test_claim_sidecar_and_tamper(void) {
    uint8_t seed[32], pk[32], sig[64], sha[32];
    unhex("9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60", seed, 32u);
    ed25519_publickey(seed, pk);

    /* Synthetic 24 KB ARW payload */
    static uint8_t media[24576];
    for (size_t i = 0; i < sizeof(media); ++i) media[i] = (uint8_t)((i * 73u + 9u) & 0xFFu);
    ed_sha256(media, sizeof(media), sha);

    char claim[PROV_CLAIM_CAP];
    char sidecar[PROV_SIDECAR_CAP];
    prov_u32 slen = prov_sign_and_build_sidecar(
        sidecar, PROV_SIDECAR_CAP, claim, PROV_CLAIM_CAP,
        seed, pk, "DSC00042.ARW", (prov_u64)sizeof(media), sha, 1798765432ULL, sig);
    CHK(slen > 250u && slen < PROV_SIDECAR_CAP, "sidecar built cleanly");
    CHK(strstr(claim, "\"schema\":\"a7cii-prov-v1\"") != NULL, "claim schema");
    CHK(strstr(claim, "\"camera\":\"ILCE-7CM2\"") != NULL, "claim camera");
    CHK(strstr(claim, "\"fw\":\"2.01\"") != NULL, "claim fw");
    CHK(strstr(claim, "\"file\":\"DSC00042.ARW\"") != NULL, "claim filename");
    CHK(strstr(claim, "\"size\":24576") != NULL, "claim size");
    CHK(strstr(claim, "\"utc\":1798765432") != NULL, "claim utc");

    /* Authentic verify */
    CHK(prov_verify_sidecar_digest(sidecar, slen, (prov_u64)sizeof(media), sha, pk) == 1,
        "authentic sidecar verifies");

    /* 1-bit media pixel tamper -> SHA-256 changes -> MUST FAIL CLOSED */
    media[12345] ^= 0x01u;
    uint8_t sha_tampered[32];
    ed_sha256(media, sizeof(media), sha_tampered);
    CHK(prov_verify_sidecar_digest(sidecar, slen, (prov_u64)sizeof(media), sha_tampered, pk) == 0,
        "1-bit media tamper rejected");
    media[12345] ^= 0x01u;

    /* 1-byte size tamper -> MUST FAIL CLOSED */
    CHK(prov_verify_sidecar_digest(sidecar, slen, (prov_u64)sizeof(media) + 1ULL, sha, pk) == 0,
        "size mismatch rejected");

    /* Claim JSON metadata tamper ("2.01" -> "2.00") -> signature MUST FAIL CLOSED */
    char bad_sc[PROV_SIDECAR_CAP];
    memcpy(bad_sc, sidecar, slen + 1u);
    char *fw_p = strstr(bad_sc, "2.01");
    CHK(fw_p != NULL, "found fw field");
    if (fw_p) {
        fw_p[3] = '0';
        CHK(prov_verify_sidecar_digest(bad_sc, slen, (prov_u64)sizeof(media), sha, pk) == 0,
            "claim metadata tamper rejected");
    }

    /* Wrong expected pubkey -> MUST FAIL CLOSED */
    uint8_t wrong_pk[32];
    memcpy(wrong_pk, pk, 32u);
    wrong_pk[0] ^= 0xFFu;
    CHK(prov_verify_sidecar_digest(sidecar, slen, (prov_u64)sizeof(media), sha, wrong_pk) == 0,
        "wrong expected pubkey rejected");

    /* > 4 GiB MP4 file size (64-bit u64 formatting + parsing roundtrip) */
    prov_u64 big_mp4 = 5368709121ULL; /* 5 GiB + 1 B */
    prov_u32 slen2 = prov_sign_and_build_sidecar(
        sidecar, PROV_SIDECAR_CAP, claim, PROV_CLAIM_CAP,
        seed, pk, "C0007.MP4", big_mp4, sha, 1798800000ULL, sig);
    CHK(slen2 > 250u, "5GB MP4 sidecar built");
    CHK(strstr(claim, "\"size\":5368709121") != NULL, "64-bit size decimal exact");
    CHK(prov_verify_sidecar_digest(sidecar, slen2, big_mp4, sha, pk) == 1,
        "5GB MP4 sidecar verifies");

    /* Unsafe filenames rejected fail-closed */
    CHK(prov_build_claim_json(claim, PROV_CLAIM_CAP, "../evil.jpg", 10u, sha, 0ULL, pk) == 0u,
        "reject path traversal filename");
    CHK(prov_build_claim_json(claim, PROV_CLAIM_CAP, "bad\"name.jpg", 10u, sha, 0ULL, pk) == 0u,
        "reject quote injection filename");
    CHK(prov_build_claim_json(claim, PROV_CLAIM_CAP, ".hidden.jpg", 10u, sha, 0ULL, pk) == 0u,
        "reject dotfile filename");
}

static void test_classifiers_barrier_and_rng(void) {
    CHK(prov_is_dcim_folder("100MSDCF") == 1, "100MSDCF valid");
    CHK(prov_is_dcim_folder("105DIPT_") == 1, "105DIPT_ valid");
    CHK(prov_is_dcim_folder("099MSDCF") == 0, "099 invalid");
    CHK(prov_is_dcim_folder("PRIVATE") == 0, "PRIVATE invalid");

    CHK(prov_is_signable_media("DSC00001.JPG", PROV_ROW_STILLS) == 1, "JPG in stills");
    CHK(prov_is_signable_media("DSC00001.ARW", PROV_ROW_STILLS) == 1, "ARW in stills");
    CHK(prov_is_signable_media("DSC00001.HIF", PROV_ROW_STILLS) == 1, "HIF in stills");
    CHK(prov_is_signable_media("C0001.MP4",    PROV_ROW_STILLS) == 0, "MP4 skipped in stills");
    CHK(prov_is_signable_media("C0001.MP4",    PROV_ROW_ALL)    == 1, "MP4 signed in all");
    CHK(prov_is_signable_media("C0001.MOV",    PROV_ROW_ALL)    == 1, "MOV signed in all");
    CHK(prov_is_signable_media("DSC00001.JPG.prov.json", PROV_ROW_ALL) == 0, "sidecar ignored");
    CHK(prov_is_signable_media("DSC00001.JPG.tmp",       PROV_ROW_ALL) == 0, "tmp ignored");

    /* 2-poll size stability barrier */
    prov_stability_t bar;
    prov_barrier_reset(&bar);
    CHK(prov_barrier_observe(&bar, "C:/DCIM/100MSDCF/DSC00001.ARW", 1048576ULL) == 0, "poll 1 growing");
    CHK(prov_barrier_observe(&bar, "C:/DCIM/100MSDCF/DSC00001.ARW", 2097152ULL) == 0, "poll 2 still growing");
    CHK(prov_barrier_observe(&bar, "C:/DCIM/100MSDCF/DSC00001.ARW", 2097152ULL) == 1, "poll 3 stable -> ready");
    CHK(prov_barrier_observe(&bar, "C:/DCIM/100MSDCF/DSC00002.ARW", 2097152ULL) == 0, "new file resets barrier");

    /* Fallback seed mixer */
    uint8_t s1[32], s2[32], zero[32];
    memset(zero, 0, sizeof(zero));
    prov_mix_fallback_seed(zero, 0u, 1798765432ULL, 12345ULL, 100ULL, 999ULL, 1ULL, 2ULL, s1);
    prov_mix_fallback_seed(zero, 0u, 1798765432ULL, 12346ULL, 100ULL, 999ULL, 1ULL, 2ULL, s2);
    CHK(memcmp(s1, zero, 32u) != 0, "fallback seed non-zero");
    CHK(memcmp(s1, s2, 32u) != 0, "fallback seed changes with clock nsec");
}

static void test_host_callbacks_and_lazy_worker(void) {
    memset(&g_prov_host_data, 0, sizeof(g_prov_host_data));

    /* Strictly lazy: avail/cond/get/Off NEVER spawn worker or mmap! */
    CHK(prov_avail() == 0u, "avail returns 0 (enabled)");
    CHK(prov_cond() == 1u, "cond returns 1 (visible)");
    CHK(prov_get() == 0u, "default row is 0 (Off)");
    CHK(g_prov_host_data.worker_state == PROV_WORKER_STOPPED, "0 eager threads on avail/cond");
    CHK(g_prov_host_data.mmap_live == 0u, "0 mmap on avail/cond");

    /* Row 0 (Off) commit: still 0 threads spawned */
    CHK(prov_set(0u) == 1u, "set(0)");
    CHK(prov_commit(1729u) == 1u, "commit(1729=Off)");
    CHK(prov_get() == 0u, "get() == 0 after Off");
    CHK(g_prov_host_data.worker_state == PROV_WORKER_STOPPED, "0 threads when Off committed");

    /* Rows 1..5 transitions + mode/request flags */
    for (uint32_t r = 1u; r < PROV_NROWS; ++r) {
        g_prov_host_data.worker_state = PROV_WORKER_STOPPED;
        CHK(prov_set(r) == 1u, "set(r)");
        CHK(prov_commit(PROV_ALIASES[r]) == 1u, "commit(alias[r])");
        CHK(prov_get() == r, "get() matches committed row");
        CHK(g_prov_host_data.worker_state == PROV_WORKER_STARTING, "lazy worker started on active row");
    }
    CHK(g_prov_host_data.mode == PROV_ROW_ALL, "mode persists as ALL after one-shot rows 3..5");
    CHK(g_prov_host_data.req_sign_now == 1u, "row 3 set req_sign_now");
    CHK(g_prov_host_data.req_rotate_key == 1u, "row 4 set req_rotate_key");
    CHK(g_prov_host_data.req_verify_last == 1u, "row 5 set req_verify_last");

    /* L38 Put-Back wipes seed, resets mode, stops worker, frees scratch */
    memset(g_prov_host_data.seed, 0xA5, 32u);
    g_prov_host_data.key_loaded = 1u;
    g_prov_host_data.mmap_live = 1u;
    g_prov_host_data.worker_state = PROV_WORKER_STOPPED;
    CHK(prov_putback() == 0u, "putback returns 0");
    CHK(g_prov_host_data.mode == PROV_ROW_OFF, "putback resets mode=Off");
    CHK(g_prov_host_data.shutdown == 1u, "putback sets shutdown=1");
    CHK(g_prov_host_data.mmap_live == 0u, "putback frees scratch");
    CHK(g_prov_host_data.key_loaded == 0u, "putback clears key_loaded");
    uint8_t or_seed = 0u;
    for (int i = 0; i < 32; ++i) or_seed |= g_prov_host_data.seed[i];
    CHK(or_seed == 0u, "putback wipes cached private seed");
}

static int emit_cross_verify_fixture(const char *out_dir) {
    uint8_t seed[32], pk[32], sig[64], sha[32];
    unhex("c5aa8df43f9f837bedb7442f31dcb7b166d38535076f094b85ce3a2e0b4458f7", seed, 32u);
    ed25519_publickey(seed, pk);

    static uint8_t media[49157]; /* > 3 x 16KB chunks, odd tail */
    for (size_t i = 0; i < sizeof(media); ++i) {
        media[i] = (uint8_t)(((i * 37u) ^ (i >> 5u) ^ 0x5Au) & 0xFFu);
    }
    ed_sha256(media, sizeof(media), sha);

    char claim[PROV_CLAIM_CAP], sidecar[PROV_SIDECAR_CAP], pk_hex[65];
    prov_u32 slen = prov_sign_and_build_sidecar(
        sidecar, PROV_SIDECAR_CAP, claim, PROV_CLAIM_CAP,
        seed, pk, "DSC00777.JPG", (prov_u64)sizeof(media), sha, 1798765432ULL, sig);
    if (slen == 0u) return 1;
    prov_hex_encode(pk, 32u, pk_hex);

    char path[512];
    FILE *fp;
    snprintf(path, sizeof(path), "%s/DSC00777.JPG", out_dir);
    fp = fopen(path, "wb");
    if (!fp || fwrite(media, 1u, sizeof(media), fp) != sizeof(media)) { if (fp) fclose(fp); return 1; }
    fclose(fp);

    snprintf(path, sizeof(path), "%s/DSC00777.JPG.prov.json", out_dir);
    fp = fopen(path, "wb");
    if (!fp || fwrite(sidecar, 1u, slen, fp) != slen) { if (fp) fclose(fp); return 1; }
    fclose(fp);

    snprintf(path, sizeof(path), "%s/PROV_PUB.KEY", out_dir);
    fp = fopen(path, "wb");
    if (!fp || fprintf(fp, "%s\n", pk_hex) < 65) { if (fp) fclose(fp); return 1; }
    fclose(fp);
    return 0;
}

int main(int argc, char **argv) {
    if (argc == 3 && strcmp(argv[1], "--emit-fixture") == 0) {
        return emit_cross_verify_fixture(argv[2]);
    }

    test_sha256_and_sha512();
    test_rfc8032_ed25519();
    test_claim_sidecar_and_tamper();
    test_classifiers_barrier_and_rng();
    test_host_callbacks_and_lazy_worker();

#if defined(__aarch64__)
    const char *tgt = "AArch64";
#else
    const char *tgt = "Host";
#endif
    printf("TARGET=%s provenance_sign_c2_v1: %d passed, %d failed\n", tgt, g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
