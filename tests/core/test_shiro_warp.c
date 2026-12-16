#include "shiro_crypto.h"
#include "shiro_json.h"
#include "shiro_warp.h"
#include "test_util.h"

static void base64_vectors(void) {
    static const struct { const char *plain, *coded; } v[] = {{"", ""}, {"f", "Zg=="}, {"fo", "Zm8="}, {"foo", "Zm9v"}, {"foob", "Zm9vYg=="}, {"fooba", "Zm9vYmE="}, {"foobar", "Zm9vYmFy"}};
    size_t i;
    char text[64];
    uint8_t back[64];
    size_t n = 0;
    for (i = 0; i < sizeof(v) / sizeof(v[0]); ++i) {
        size_t plain_len = strlen(v[i].plain);
        CHECK_EQ_INT(shiro_base64_encode((const uint8_t *)v[i].plain, plain_len, text, sizeof(text), &n), SHIRO_OK);
        CHECK_EQ_INT(n, strlen(v[i].coded));
        CHECK(strcmp(text, v[i].coded) == 0);
        CHECK_EQ_INT(shiro_base64_decode(v[i].coded, strlen(v[i].coded), back, sizeof(back), &n), SHIRO_OK);
        CHECK_EQ_INT(n, plain_len);
        CHECK_MEM(back, v[i].plain, plain_len);
    }
    /* a 32 byte key is 44 characters with one padding */
    {
        uint8_t key[32];
        char coded[64];
        size_t k;
        for (k = 0; k < 32; ++k) key[k] = (uint8_t)(k * 9 + 1);
        CHECK_EQ_INT(shiro_base64_encode(key, 32, coded, sizeof(coded), &n), SHIRO_OK);
        CHECK_EQ_INT(n, 44);
        CHECK_EQ_INT(shiro_base64_decode(coded, n, back, sizeof(back), &n), SHIRO_OK);
        CHECK_EQ_INT(n, 32);
        CHECK_MEM(back, key, 32);
    }
}

static void base64_rejections(void) {
    uint8_t out[16];
    size_t n = 0;
    CHECK_EQ_INT(shiro_base64_decode("Zg=", 3, out, sizeof(out), &n), SHIRO_E_MALFORMED);        /* length */
    CHECK_EQ_INT(shiro_base64_decode("Zg", 2, out, sizeof(out), &n), SHIRO_E_MALFORMED);         /* no padding */
    CHECK_EQ_INT(shiro_base64_decode("Zm9=", 4, out, sizeof(out), &n), SHIRO_E_MALFORMED);       /* stray bits */
    CHECK_EQ_INT(shiro_base64_decode("Zh==", 4, out, sizeof(out), &n), SHIRO_E_MALFORMED);
    CHECK_EQ_INT(shiro_base64_decode("Zg==Zg==", 8, out, sizeof(out), &n), SHIRO_E_MALFORMED);   /* padding in the middle */
    CHECK_EQ_INT(shiro_base64_decode("Zm9*", 4, out, sizeof(out), &n), SHIRO_E_MALFORMED);
    CHECK_EQ_INT(shiro_base64_decode("Zm9v\n", 5, out, sizeof(out), &n), SHIRO_E_MALFORMED);
    CHECK_EQ_INT(shiro_base64_decode("Zm-_", 4, out, sizeof(out), &n), SHIRO_E_MALFORMED);       /* the url alphabet is not this one */
    CHECK_EQ_INT(shiro_base64_decode("Zg=a", 4, out, sizeof(out), &n), SHIRO_E_MALFORMED);
    CHECK_EQ_INT(shiro_base64_decode("Zm9vYmFy", 8, out, 5, &n), SHIRO_E_LIMIT);
    CHECK_EQ_INT(shiro_base64_decode("Zm9vYg==", 8, out, 3, &n), SHIRO_E_LIMIT);
    CHECK_EQ_INT(shiro_base64_decode(NULL, 0, out, sizeof(out), &n), SHIRO_E_ARG);
    {
        char tiny[4];
        CHECK_EQ_INT(shiro_base64_encode((const uint8_t *)"foo", 3, tiny, sizeof(tiny), &n), SHIRO_E_LIMIT);
    }
}

static void ipv4_parsing(void) {
    uint32_t ip = 1;
    CHECK_EQ_INT(shiro_warp_parse_ipv4("172.16.0.2", 10, &ip), SHIRO_OK);
    CHECK_EQ_INT(ip, 0xAC100002u);
    CHECK_EQ_INT(shiro_warp_parse_ipv4("0.0.0.0", 7, &ip), SHIRO_OK);
    CHECK_EQ_INT(ip, 0);
    CHECK_EQ_INT(shiro_warp_parse_ipv4("255.255.255.255", 15, &ip), SHIRO_OK);
    CHECK_EQ_INT(ip, 0xFFFFFFFFu);
    CHECK_EQ_INT(shiro_warp_parse_ipv4("256.1.1.1", 9, &ip), SHIRO_E_MALFORMED);
    CHECK_EQ_INT(shiro_warp_parse_ipv4("1.2.3", 5, &ip), SHIRO_E_MALFORMED);
    CHECK_EQ_INT(shiro_warp_parse_ipv4("1.2.3.4.5", 9, &ip), SHIRO_E_MALFORMED);
    CHECK_EQ_INT(shiro_warp_parse_ipv4("01.2.3.4", 8, &ip), SHIRO_E_MALFORMED);
    CHECK_EQ_INT(shiro_warp_parse_ipv4("1.2.3.4 ", 8, &ip), SHIRO_E_MALFORMED);
    CHECK_EQ_INT(shiro_warp_parse_ipv4("1..3.4", 6, &ip), SHIRO_E_MALFORMED);
    CHECK_EQ_INT(shiro_warp_parse_ipv4("", 0, &ip), SHIRO_E_MALFORMED);
    CHECK_EQ_INT(shiro_warp_parse_ipv4("1.2.3.a", 7, &ip), SHIRO_E_MALFORMED);
    CHECK_EQ_INT(shiro_warp_parse_ipv4("1111.2.3.4", 10, &ip), SHIRO_E_MALFORMED);
}

static void key_generation(void) {
    uint8_t a[32], pa[32], b[32], pb[32], check[32];
    CHECK_EQ_INT(shiro_warp_generate_key(a, pa), SHIRO_OK);
    CHECK_EQ_INT(shiro_warp_generate_key(b, pb), SHIRO_OK);
    CHECK_EQ_INT(a[0] & 7, 0);
    CHECK_EQ_INT(a[31] & 0x80, 0);
    CHECK_EQ_INT(a[31] & 0x40, 0x40);
    CHECK(memcmp(a, b, 32) != 0);
    CHECK_EQ_INT(shiro_x25519_public(a, check), SHIRO_OK);
    CHECK_MEM(check, pa, 32);
    CHECK_EQ_INT(shiro_warp_generate_key(NULL, pa), SHIRO_E_ARG);
}

static void registration_body(void) {
    uint8_t pub[32];
    char body[512];
    size_t n = 0;
    shiro_json_doc *doc = NULL;
    const shiro_json *root;
    size_t len = 0;
    uint8_t back[32];
    size_t got = 0;
    memset(pub, 0x11, sizeof(pub));
    CHECK_EQ_INT(shiro_warp_registration_body(pub, "abcdefghijklmnopqrstuv", "2026-10-21T12:34:56.789Z", body, sizeof(body), &n), SHIRO_OK);
    CHECK_EQ_INT(shiro_json_parse(body, n, &doc), SHIRO_OK);
    root = shiro_json_root(doc);
    CHECK_EQ_INT(shiro_json_kind(root), SHIRO_JSON_OBJECT);
    CHECK(strcmp(shiro_json_string(shiro_json_get(root, "install_id"), &len), "abcdefghijklmnopqrstuv") == 0);
    CHECK(strcmp(shiro_json_string(shiro_json_get(root, "tos"), &len), "2026-10-21T12:34:56.789Z") == 0);
    CHECK(strcmp(shiro_json_string(shiro_json_get(root, "type"), &len), "Android") == 0);
    CHECK(strcmp(shiro_json_string(shiro_json_get(root, "fcm_token"), &len), "") == 0);
    {
        const char *key = shiro_json_string(shiro_json_get(root, "key"), &len);
        CHECK_EQ_INT(len, 44);
        CHECK_EQ_INT(shiro_base64_decode(key, len, back, sizeof(back), &got), SHIRO_OK);
        CHECK_MEM(back, pub, 32);
    }
    shiro_json_free(doc);
    CHECK_EQ_INT(shiro_warp_registration_body(pub, "short", "t", body, sizeof(body), &n), SHIRO_E_ARG);
    CHECK_EQ_INT(shiro_warp_registration_body(pub, "abcdefghijklmnopqrst\"v", "t", body, sizeof(body), &n), SHIRO_E_ARG);
    CHECK_EQ_INT(shiro_warp_registration_body(pub, "abcdefghijklmnopqrstuv", "t", body, 40, &n), SHIRO_E_LIMIT);
}

static const char good_answer[] =
    "{\"id\":\"a1b2\",\"type\":\"a\",\"key\":\"x\",\"account\":{\"id\":\"q\",\"account_type\":\"free\"},"
    "\"config\":{\"client_id\":\"AEOY\",\"peers\":[{\"public_key\":\"bmXOC+F1FxEMF9dyiK2H5/1SUtzH0JuVo51h2wPfgyo=\","
    "\"endpoint\":{\"v4\":\"162.159.192.1:0\",\"v6\":\"[2606:4700:d0::a29f:c001]:0\",\"host\":\"engage.cloudflareclient.com:2408\","
    "\"ports\":[2408,500,1701,4500]}}],\"interface\":{\"addresses\":{\"v4\":\"172.16.0.2\",\"v6\":\"2606:4700:110:8d95:a92:92b6:b54a:d22f\"}},"
    "\"services\":{\"http_proxy\":\"172.16.0.1:2480\"}},\"token\":\"t\",\"warp_enabled\":true}";

/* out = in with the first from replaced by to; 0 when from is not there. in and out may be the same buffer */
static int replace_in(char *out, size_t cap, const char *in, const char *from, const char *to) {
    char copy[2048];
    const char *at = strstr(in, from);
    size_t pre;
    if (!at || strlen(in) + strlen(to) >= cap || strlen(in) >= sizeof(copy)) return 0;
    strcpy(copy, in);
    pre = (size_t)(at - in);
    memcpy(out, copy, pre);
    strcpy(out + pre, to);
    strcat(out, copy + pre + strlen(from));
    return 1;
}

static void registration_parse(void) {
    uint8_t priv[32];
    shiro_warp_identity id;
    size_t i;
    memset(priv, 0x22, sizeof(priv));
    CHECK_EQ_INT(shiro_warp_parse_registration(good_answer, strlen(good_answer), priv, &id), SHIRO_OK);
    CHECK_MEM(id.private_key, priv, 32);
    CHECK_EQ_INT(id.address, 0xAC100002u);
    CHECK_EQ_INT(id.endpoint_ip, 0xA29FC001u);
    CHECK_EQ_INT(id.port_count, 4);
    CHECK_EQ_INT(id.ports[0], 2408);
    CHECK_EQ_INT(id.ports[3], 4500);
    CHECK_EQ_INT(id.has_reserved, 1);
    CHECK_EQ_INT(id.reserved[0], 0x00);
    CHECK_EQ_INT(id.reserved[1], 0x43);
    CHECK_EQ_INT(id.reserved[2], 0x98);
    CHECK_EQ_INT(id.peer_public[0], 0x6e);
    CHECK_EQ_INT(id.peer_public[31], 0x2a);

    /* each of these damages one thing the parser relies on */
    {
        static const struct { const char *from, *to; } damage[] = {
            {"\"config\"", "\"conf\""},
            {"\"peers\":[", "\"peers\":{"},
            {"bmXOC+F1FxEMF9dyiK2H5/1SUtzH0JuVo51h2wPfgyo=", "bmXOC+F1FxEMF9dyiK2H5/1SUtzH0JuVo51h2wPfgyo"},
            {"bmXOC+F1FxEMF9dyiK2H5/1SUtzH0JuVo51h2wPfgyo=", "bmXOC+F1FxEMF9dyiK2H5/1SUtzH0JuVo51h2wPfgyA"},
            {"162.159.192.1:0", "162.159.192.300:0"},
            {"162.159.192.1:0", "engage.cloudflareclient.com:0"},
            {"172.16.0.2", "172.16.0"},
            {"172.16.0.2", "0.0.0.0"},
            {"\"v4\":\"162", "\"v4\":162"},
            {"[2408,500,1701,4500]", "[2408,0,1701,4500]"},
            {"[2408,500,1701,4500]", "[2408,70000,1701,4500]"},
            {"[2408,500,1701,4500]", "[2408,\"500\",1701,4500]"},
            {"\"interface\"", "\"iface\""},
            {"\"addresses\":{", "\"addresses\":[{"}
        };
        for (i = 0; i < sizeof(damage) / sizeof(damage[0]); ++i) {
            char text[2048];
            CHECK(replace_in(text, sizeof(text), good_answer, damage[i].from, damage[i].to));
            CHECK_EQ_INT(shiro_warp_parse_registration(text, strlen(text), priv, &id), SHIRO_E_MALFORMED);
            CHECK_EQ_INT(id.port_count, 0);
        }
    }
    /* no ports list: the port in the host text is used */
    {
        char text[2048];
        replace_in(text, sizeof(text), good_answer, ",\"ports\":[2408,500,1701,4500]", "");
        replace_in(text, sizeof(text), text, "162.159.192.1:0", "162.159.192.1:2408");
        CHECK_EQ_INT(shiro_warp_parse_registration(text, strlen(text), priv, &id), SHIRO_OK);
        CHECK_EQ_INT(id.port_count, 1);
        CHECK_EQ_INT(id.ports[0], 2408);
    }
    /* no client id that decodes to three bytes: no reserved bytes */
    {
        char text[2048];
        char *c;
        strcpy(text, good_answer);
        c = strstr(text, "AEOY");
        memcpy(c, "AEO", 3);
        c[3] = '=';   /* decodes to two bytes, not three */
        CHECK_EQ_INT(shiro_warp_parse_registration(text, strlen(text), priv, &id), SHIRO_OK);
        CHECK_EQ_INT(id.has_reserved, 0);
    }
    CHECK_EQ_INT(shiro_warp_parse_registration("[]", 2, priv, &id), SHIRO_E_MALFORMED);
    CHECK_EQ_INT(shiro_warp_parse_registration("not json", 8, priv, &id), SHIRO_E_MALFORMED);
    CHECK_EQ_INT(shiro_warp_parse_registration("{}", 2, priv, &id), SHIRO_E_MALFORMED);
    CHECK_EQ_INT(shiro_warp_parse_registration(NULL, 0, priv, &id), SHIRO_E_ARG);
}

static void profile_and_endpoints(void) {
    uint8_t priv[32];
    shiro_warp_identity id;
    shiro_warp_profile profile;
    shiro_wg_config cfg;
    uint8_t blob[1024];
    size_t n = 0, i, different = 0;
    uint32_t first_ip = 0, ip;
    uint16_t port, first_port = 0;
    memset(priv, 0x33, sizeof(priv));
    priv[31] = 0x40;
    CHECK_EQ_INT(shiro_warp_parse_registration(good_answer, strlen(good_answer), priv, &id), SHIRO_OK);
    CHECK_EQ_INT(shiro_warp_wg_config(&id, &profile, &cfg), SHIRO_OK);
    CHECK_EQ_INT(cfg.junk_count, 4);
    CHECK_EQ_INT(cfg.junk_min, 40);
    CHECK_EQ_INT(cfg.junk_max, 70);
    CHECK_EQ_INT(cfg.has_reserved, 1);
    CHECK_MEM(cfg.private_key, id.private_key, 32);
    CHECK_MEM(cfg.peer_public, id.peer_public, 32);
    CHECK_EQ_INT(cfg.h1 | cfg.h2 | cfg.h4 | cfg.s1 | cfg.s2, 0);
    CHECK_EQ_INT(shiro_wg_signature_render(cfg.signature[0], 0, blob, sizeof(blob), &n), SHIRO_OK);
    CHECK(n > 300 && n < 400);
    CHECK_MEM(blob, "INVITE sip:bob@biloxi.com SIP/2.0\r\n", 35);
    CHECK_MEM(blob + n - 4, "\r\n\r\n", 4);
    CHECK_EQ_INT(shiro_wg_signature_render(cfg.signature[1], 0, blob, sizeof(blob), &n), SHIRO_OK);
    CHECK_MEM(blob, "SIP/2.0 100 Trying\r\n", 20);
    CHECK_MEM(blob + n - 4, "\r\n\r\n", 4);
    CHECK_EQ_INT(shiro_warp_wg_config(NULL, &profile, &cfg), SHIRO_E_ARG);

    for (i = 0; i < 4; ++i) {
        CHECK_EQ_INT(shiro_warp_endpoint(&id, i ? (unsigned)i + 1 : 0, &ip, &port), SHIRO_OK);
        CHECK_EQ_INT(ip, id.endpoint_ip);
        CHECK_EQ_INT(port, id.ports[i]);
    }
    CHECK_EQ_INT(shiro_warp_endpoint(&id, 1, &ip, &port), SHIRO_OK);
    CHECK_EQ_INT(ip, 0x08067000u);
    CHECK_EQ_INT(port, 854);
    id.endpoint_ip = ip;
    CHECK_EQ_INT(shiro_warp_endpoint(&id, 1, &ip, &port), SHIRO_OK);
    CHECK(ip >= 0xa29fc001u && ip <= 0xa29fc0feu);
    CHECK_EQ_INT(port, 2408);
    for (i = 5; i < 40; ++i) {
        CHECK_EQ_INT(shiro_warp_endpoint(&id, (unsigned)i, &ip, &port), SHIRO_OK);
        CHECK(ip != id.endpoint_ip);
        CHECK(ip >= 0xa29fc001u && ip <= 0xa29fc0feu);
        CHECK_EQ_INT(port, 2408);
        if (i == 5) {
            first_ip = ip;
            first_port = port;
        } else if (ip != first_ip || port != first_port) {
            ++different;
        }
    }
    CHECK(different > 20);
    shiro_warp_retry retry = {0};
    shiro_warp_path path;
    uint32_t original_ip = id.endpoint_ip;
    id.endpoint_ip = 0xa29fc001u;
    unsigned seen = 0;
    for (unsigned alt = 0; alt < 6; ++alt) {
        CHECK_EQ_INT(shiro_warp_next_endpoint(&id, &retry, 1, &path), SHIRO_OK);
        CHECK(path.ip != id.endpoint_ip);
        if (path.ip == 0xa29fc002u && path.port == 2408) seen |= 1;
        if (path.ip == 0xa29fc007u && path.port == 2408) seen |= 2;
        if (path.ip == 0xa29fc009u && path.port == 2408) seen |= 4;
    }
    CHECK_EQ_INT(seen, 7);
    memset(&retry, 0, sizeof(retry));
    id.endpoint_ip = original_ip;
    id.port_count = SHIRO_WARP_MAX_PORTS;
    for (i = 0; i < id.port_count; ++i) id.ports[i] = (uint16_t)(800 + i);
    for (unsigned run = 0; run < 6; ++run) {
        for (unsigned attempt = 0; attempt < 5; ++attempt) {
            CHECK_EQ_INT(shiro_warp_next_endpoint(&id, &retry, attempt, &path), SHIRO_OK);
            if (attempt % 2) CHECK(path.ip != id.endpoint_ip);
            else CHECK_EQ_INT(path.port, 800 + (run * 3 + attempt / 2) % SHIRO_WARP_MAX_PORTS);
        }
    }
    retry.preferred = path;
    retry.preferred.local_port = 51000;
    CHECK_EQ_INT(shiro_warp_next_endpoint(&id, &retry, 0, &path), SHIRO_OK);
    CHECK_EQ_INT(path.port, 801);
    CHECK_EQ_INT(path.local_port, 51000);
    CHECK_EQ_INT(shiro_warp_next_endpoint(&id, &retry, 0, &path), SHIRO_OK);
    CHECK_EQ_INT(path.port, 802);
    CHECK_EQ_INT(path.local_port, 0);
    memset(&retry, 0, sizeof(retry));
    id.endpoint_ip = 0xa29fc002u;
    CHECK_EQ_INT(shiro_warp_next_endpoint(&id, &retry, 1, &path), SHIRO_OK);
    CHECK_EQ_INT(path.port, 854);
    CHECK_EQ_INT(shiro_warp_next_endpoint(&id, &retry, 3, &path), SHIRO_OK);
    CHECK_EQ_INT(path.port, 859);
    id.port_count = 0;
    CHECK_EQ_INT(shiro_warp_endpoint(&id, 0, &ip, &port), SHIRO_OK);
    CHECK_EQ_INT(ip, id.endpoint_ip);
    CHECK_EQ_INT(port, 2408);
    id.port_count = SHIRO_WARP_MAX_PORTS + 1;
    CHECK_EQ_INT(shiro_warp_endpoint(&id, 2, &ip, &port), SHIRO_E_ARG);
    CHECK_EQ_INT(ip, 0);
    CHECK_EQ_INT(port, 0);
    id.port_count = 1;
    id.ports[0] = 0;
    CHECK_EQ_INT(shiro_warp_endpoint(&id, 0, &ip, &port), SHIRO_E_ARG);
    CHECK_EQ_INT(ip, 0);
    id.endpoint_ip = 0;
    CHECK_EQ_INT(shiro_warp_endpoint(&id, 0, &ip, &port), SHIRO_E_ARG);
}

static void registration_reasons(void) {
    static const struct { shiro_status status; int http; const char *reason; } v[] = {
        {SHIRO_E_IO, 0, "unreachable"},       {SHIRO_E_TIMEOUT, 0, "unreachable"},   {SHIRO_E_EOF, 0, "unreachable"},
        {SHIRO_E_SECURITY, 0, "certificate"}, {SHIRO_E_RPC, 429, "rate limited"},    {SHIRO_E_RPC, 500, "server error"},
        {SHIRO_E_RPC, 599, "server error"},   {SHIRO_E_RPC, 403, "refused"},         {SHIRO_E_RPC, 0, "refused"},
        {SHIRO_E_RPC, 600, "refused"},        {SHIRO_E_MALFORMED, 200, "bad answer"}, {SHIRO_E_TRUNCATED, 200, "bad answer"},
        {SHIRO_E_LIMIT, 200, "bad answer"},   {SHIRO_E_STORAGE, 200, "storage"},     {SHIRO_E_PROXY, 0, "proxy"},
        {SHIRO_E_PROXY_AUTH, 407, "proxy"},   {SHIRO_E_NOTFOUND, 0, "missing roots"}, {SHIRO_E_NOMEM, 0, "failed"},
        {SHIRO_E_CRYPTO, 0, "failed"}};
    size_t i;
    for (i = 0; i < sizeof(v) / sizeof(v[0]); ++i) CHECK(strcmp(shiro_warp_registration_reason(v[i].status, v[i].http), v[i].reason) == 0);
    /* a code on a call that did not fail with RPC changes nothing */
    CHECK(strcmp(shiro_warp_registration_reason(SHIRO_E_IO, 429), "unreachable") == 0);
    /* an unknown status still has a reason */
    CHECK(strcmp(shiro_warp_registration_reason((shiro_status)-99, 0), "failed") == 0);
}

int main(void) {
    registration_reasons();
    base64_vectors();
    base64_rejections();
    ipv4_parsing();
    key_generation();
    registration_body();
    registration_parse();
    profile_and_endpoints();
    return test_finish("test_shiro_warp");
}
