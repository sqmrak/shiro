#include "shiro_warp.h"

#include <stdio.h>
#include <string.h>

#include "shiro_bytes.h"
#include "shiro_crypto.h"
#include "shiro_random.h"
#include "shiro_json.h"

static const char b64_alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

shiro_status shiro_base64_encode(const uint8_t *data, size_t len, char *out, size_t cap, size_t *out_len) {
    size_t need = (len + 2) / 3 * 4, i, o = 0;
    if (out_len) *out_len = 0;
    if (!out || !out_len || (len && !data)) return SHIRO_E_ARG;
    if (cap < need + 1) return SHIRO_E_LIMIT;
    for (i = 0; i + 3 <= len; i += 3) {
        uint32_t v = (uint32_t)data[i] << 16 | (uint32_t)data[i + 1] << 8 | data[i + 2];
        out[o++] = b64_alphabet[v >> 18 & 63];
        out[o++] = b64_alphabet[v >> 12 & 63];
        out[o++] = b64_alphabet[v >> 6 & 63];
        out[o++] = b64_alphabet[v & 63];
    }
    if (len - i == 1) {
        uint32_t v = (uint32_t)data[i] << 16;
        out[o++] = b64_alphabet[v >> 18 & 63];
        out[o++] = b64_alphabet[v >> 12 & 63];
        out[o++] = '=';
        out[o++] = '=';
    } else if (len - i == 2) {
        uint32_t v = (uint32_t)data[i] << 16 | (uint32_t)data[i + 1] << 8;
        out[o++] = b64_alphabet[v >> 18 & 63];
        out[o++] = b64_alphabet[v >> 12 & 63];
        out[o++] = b64_alphabet[v >> 6 & 63];
        out[o++] = '=';
    }
    out[o] = 0;
    *out_len = o;
    return SHIRO_OK;
}

static int b64_value(char c) {
    const char *p = memchr(b64_alphabet, c, 64);
    return c && p ? (int)(p - b64_alphabet) : -1;
}

shiro_status shiro_base64_decode(const char *text, size_t text_len, uint8_t *out, size_t cap, size_t *out_len) {
    size_t i, o = 0;
    if (out_len) *out_len = 0;
    if (!text || !out_len || (cap && !out)) return SHIRO_E_ARG;
    if (text_len % 4 != 0) return SHIRO_E_MALFORMED;
    for (i = 0; i < text_len; i += 4) {
        int a = b64_value(text[i]), b = b64_value(text[i + 1]), c, d;
        int last = i + 4 == text_len;
        uint32_t v;
        if (a < 0 || b < 0) return SHIRO_E_MALFORMED;
        if (last && text[i + 2] == '=') {
            if (text[i + 3] != '=' || (b & 15) != 0) return SHIRO_E_MALFORMED;
            if (cap - o < 1) return SHIRO_E_LIMIT;
            out[o++] = (uint8_t)(a << 2 | b >> 4);
            continue;
        }
        c = b64_value(text[i + 2]);
        if (c < 0) return SHIRO_E_MALFORMED;
        if (last && text[i + 3] == '=') {
            if ((c & 3) != 0) return SHIRO_E_MALFORMED;
            if (cap - o < 2) return SHIRO_E_LIMIT;
            v = (uint32_t)a << 10 | (uint32_t)b << 4 | (uint32_t)c >> 2;
            out[o++] = (uint8_t)(v >> 8);
            out[o++] = (uint8_t)v;
            continue;
        }
        d = b64_value(text[i + 3]);
        if (d < 0) return SHIRO_E_MALFORMED;
        if (cap - o < 3) return SHIRO_E_LIMIT;
        v = (uint32_t)a << 18 | (uint32_t)b << 12 | (uint32_t)c << 6 | (uint32_t)d;
        out[o++] = (uint8_t)(v >> 16);
        out[o++] = (uint8_t)(v >> 8);
        out[o++] = (uint8_t)v;
    }
    *out_len = o;
    return SHIRO_OK;
}

shiro_status shiro_warp_parse_ipv4(const char *text, size_t len, uint32_t *out) {
    uint32_t value = 0;
    size_t i = 0;
    int part;
    if (out) *out = 0;
    if (!text || !out) return SHIRO_E_ARG;
    for (part = 0; part < 4; ++part) {
        unsigned n = 0;
        size_t start = i;
        while (i < len && text[i] >= '0' && text[i] <= '9') {
            n = n * 10 + (unsigned)(text[i] - '0');
            if (n > 255) return SHIRO_E_MALFORMED;
            ++i;
        }
        if (i == start || i - start > 3 || (text[start] == '0' && i - start > 1)) return SHIRO_E_MALFORMED;
        value = value << 8 | n;
        if (part < 3) {
            if (i >= len || text[i] != '.') return SHIRO_E_MALFORMED;
            ++i;
        }
    }
    if (i != len) return SHIRO_E_MALFORMED;
    *out = value;
    return SHIRO_OK;
}

shiro_status shiro_warp_generate_key(uint8_t private_key[SHIRO_WG_KEY_LEN], uint8_t public_key[SHIRO_WG_KEY_LEN]) {
    if (!private_key || !public_key) return SHIRO_E_ARG;
    if (shiro_random(private_key, SHIRO_WG_KEY_LEN) != SHIRO_OK) return SHIRO_E_CRYPTO;
    /* the clamping of RFC 7748, done here as well so the stored key is the one every WireGuard tool would write */
    private_key[0] &= 248;
    private_key[31] &= 127;
    private_key[31] |= 64;
    return shiro_x25519_public(private_key, public_key);
}

shiro_status shiro_warp_registration_body(const uint8_t public_key[SHIRO_WG_KEY_LEN], const char *install_id, const char *tos, char *out, size_t cap,
                                              size_t *len) {
    char key[64];
    size_t key_len = 0, i;
    shiro_json_out json;
    if (len) *len = 0;
    if (!public_key || !install_id || !tos || !out || !len) return SHIRO_E_ARG;
    if (strlen(install_id) != SHIRO_WARP_INSTALL_ID_LEN) return SHIRO_E_ARG;
    for (i = 0; install_id[i]; ++i) {
        char c = install_id[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))) return SHIRO_E_ARG;
    }
    if (shiro_base64_encode(public_key, SHIRO_WG_KEY_LEN, key, sizeof(key), &key_len) != SHIRO_OK) return SHIRO_E_ARG;
    shiro_json_out_init(&json, out, cap);
    shiro_json_out_object(&json);
    shiro_json_out_key(&json, "key");
    shiro_json_out_string(&json, key);
    shiro_json_out_key(&json, "install_id");
    shiro_json_out_string(&json, install_id);
    shiro_json_out_key(&json, "fcm_token");
    shiro_json_out_string(&json, "");
    shiro_json_out_key(&json, "tos");
    shiro_json_out_string(&json, tos);
    shiro_json_out_key(&json, "model");
    shiro_json_out_string(&json, "iPhone");
    shiro_json_out_key(&json, "serial_number");
    shiro_json_out_string(&json, "");
    shiro_json_out_key(&json, "locale");
    shiro_json_out_string(&json, "en_US");
    shiro_json_out_key(&json, "type");
    shiro_json_out_string(&json, "Android");
    shiro_json_out_end(&json);
    return shiro_json_out_finish(&json, len);
}

static const shiro_json *member(const shiro_json *object, const char *key, shiro_json_type type) {
    const shiro_json *node = shiro_json_get(object, key);
    return node && shiro_json_kind(node) == type ? node : NULL;
}

static shiro_status key_of(const shiro_json *object, const char *key, uint8_t out[SHIRO_WG_KEY_LEN]) {
    const shiro_json *node = member(object, key, SHIRO_JSON_STRING);
    size_t text_len = 0, got = 0;
    const char *text;
    if (!node) return SHIRO_E_MALFORMED;
    text = shiro_json_string(node, &text_len);
    if (!text || shiro_base64_decode(text, text_len, out, SHIRO_WG_KEY_LEN, &got) != SHIRO_OK || got != SHIRO_WG_KEY_LEN) return SHIRO_E_MALFORMED;
    return SHIRO_OK;
}

/* "1.2.3.4" or "1.2.3.4:5" */
static shiro_status host_of(const char *text, size_t len, uint32_t *ip) {
    const char *colon = memchr(text, ':', len);
    return shiro_warp_parse_ipv4(text, colon ? (size_t)(colon - text) : len, ip);
}

shiro_status shiro_warp_parse_registration(const char *json, size_t len, const uint8_t private_key[SHIRO_WG_KEY_LEN], shiro_warp_identity *out) {
    shiro_json_doc *doc = NULL;
    const shiro_json *root, *config, *peers, *peer, *endpoint, *iface, *addresses, *ports, *port, *node;
    shiro_warp_identity id;
    shiro_status status = SHIRO_E_MALFORMED;
    const char *text;
    size_t text_len = 0, got = 0;
    if (out) memset(out, 0, sizeof(*out));
    if (!json || !private_key || !out) return SHIRO_E_ARG;
    memset(&id, 0, sizeof(id));
    if (shiro_json_parse(json, len, &doc) != SHIRO_OK) return SHIRO_E_MALFORMED;
    root = shiro_json_root(doc);
    config = member(root, "config", SHIRO_JSON_OBJECT);
    peers = config ? member(config, "peers", SHIRO_JSON_ARRAY) : NULL;
    peer = peers ? shiro_json_first(peers) : NULL;
    if (!peer || shiro_json_kind(peer) != SHIRO_JSON_OBJECT) goto done;
    if (key_of(peer, "public_key", id.peer_public) != SHIRO_OK) goto done;
    endpoint = member(peer, "endpoint", SHIRO_JSON_OBJECT);
    node = endpoint ? member(endpoint, "v4", SHIRO_JSON_STRING) : NULL;
    text = node ? shiro_json_string(node, &text_len) : NULL;
    if (!text || host_of(text, text_len, &id.endpoint_ip) != SHIRO_OK || id.endpoint_ip == 0) goto done;
    ports = member(endpoint, "ports", SHIRO_JSON_ARRAY);
    for (port = ports ? shiro_json_first(ports) : NULL; port; port = shiro_json_next(port)) {
        int64_t value = 0;
        if (shiro_json_int(port, &value) != SHIRO_OK || value < 1 || value > 65535) goto done;
        if (id.port_count < SHIRO_WARP_MAX_PORTS) id.ports[id.port_count++] = (uint16_t)value;
    }
    /* an answer without ports is still usable: the port comes from the host text, or from the fallbacks later */
    if (id.port_count == 0 && text) {
        const char *colon = memchr(text, ':', text_len);
        if (colon) {
            unsigned long p = 0;
            const char *c;
            for (c = colon + 1; c < text + text_len; ++c) {
                if (*c < '0' || *c > '9') goto done;
                p = p * 10 + (unsigned long)(*c - '0');
                if (p > 65535) goto done;
            }
            if (p > 0) id.ports[id.port_count++] = (uint16_t)p;
        }
    }
    iface = member(config, "interface", SHIRO_JSON_OBJECT);
    addresses = iface ? member(iface, "addresses", SHIRO_JSON_OBJECT) : NULL;
    node = addresses ? member(addresses, "v4", SHIRO_JSON_STRING) : NULL;
    text = node ? shiro_json_string(node, &text_len) : NULL;
    if (!text || shiro_warp_parse_ipv4(text, text_len, &id.address) != SHIRO_OK || id.address == 0) goto done;
    /* the client id is the three bytes WARP wants in the reserved places of every header; an account without one still works for a server that does not ask */
    node = member(config, "client_id", SHIRO_JSON_STRING);
    text = node ? shiro_json_string(node, &text_len) : NULL;
    if (text && shiro_base64_decode(text, text_len, id.reserved, sizeof(id.reserved), &got) == SHIRO_OK && got == sizeof(id.reserved)) id.has_reserved = 1;
    memcpy(id.private_key, private_key, SHIRO_WG_KEY_LEN);
    *out = id;
    status = SHIRO_OK;
done:
    shiro_json_free(doc);
    shiro_wipe(&id, sizeof(id));
    return status;
}

/* the text WARP clients put in the signature datagrams, with the line ends of SIP */
static const char sip_invite[] =
    "INVITE sip:bob@biloxi.com SIP/2.0\r\n"
    "Via: SIP/2.0/UDP pc33.atlanta.com;branch=z9hG4bK776asdhds\r\n"
    "Max-Forwards: 70\r\n"
    "To: Bob <sip:bob@biloxi.com>\r\n"
    "From: Alice <sip:alice@atlanta.com>;tag=1928301774\r\n"
    "Call-ID: a84b4c76e66710@pc33.atlanta.com\r\n"
    "CSeq: 314159 INVITE\r\n"
    "Contact: <sip:alice@pc33.atlanta.com>\r\n"
    "Content-Type: application/sdp\r\n"
    "Content-Length: 0\r\n\r\n";
static const char sip_trying[] =
    "SIP/2.0 100 Trying\r\n"
    "Via: SIP/2.0/UDP pc33.atlanta.com;branch=z9hG4bK776asdhds\r\n"
    "To: Bob <sip:bob@biloxi.com>\r\n"
    "From: Alice <sip:alice@atlanta.com>;tag=1928301774\r\n"
    "Call-ID: a84b4c76e66710@pc33.atlanta.com\r\n"
    "CSeq: 314159 INVITE\r\n"
    "Content-Length: 0\r\n\r\n";

static shiro_status hex_signature(const char *text, size_t len, char *out, size_t cap) {
    static const char hex[] = "0123456789abcdef";
    size_t i, o = 0;
    if (cap < 5 + len * 2 + 2) return SHIRO_E_LIMIT;
    memcpy(out, "<b 0x", 5);
    o = 5;
    for (i = 0; i < len; ++i) {
        out[o++] = hex[(uint8_t)text[i] >> 4];
        out[o++] = hex[(uint8_t)text[i] & 15];
    }
    out[o++] = '>';
    out[o] = 0;
    return SHIRO_OK;
}

shiro_status shiro_warp_wg_config(const shiro_warp_identity *identity, shiro_warp_profile *profile, shiro_wg_config *out) {
    shiro_status status;
    if (out) memset(out, 0, sizeof(*out));
    if (!identity || !profile || !out) return SHIRO_E_ARG;
    status = hex_signature(sip_invite, sizeof(sip_invite) - 1, profile->signature[0], sizeof(profile->signature[0]));
    if (status != SHIRO_OK) return status;
    status = hex_signature(sip_trying, sizeof(sip_trying) - 1, profile->signature[1], sizeof(profile->signature[1]));
    if (status != SHIRO_OK) return status;
    memcpy(out->private_key, identity->private_key, SHIRO_WG_KEY_LEN);
    memcpy(out->peer_public, identity->peer_public, SHIRO_WG_KEY_LEN);
    memcpy(out->reserved, identity->reserved, sizeof(out->reserved));
    out->has_reserved = identity->has_reserved;
    out->junk_count = 4;
    out->junk_min = 40;
    out->junk_max = 70;
    out->signature[0] = profile->signature[0];
    out->signature[1] = profile->signature[1];
    return shiro_wg_config_check(out);
}

const char *shiro_warp_registration_reason(shiro_status status, int http_status) {
    switch (status) {
    case SHIRO_E_IO:
    case SHIRO_E_TIMEOUT:
    case SHIRO_E_EOF:
        return "unreachable";
    case SHIRO_E_SECURITY:
        return "certificate";
    case SHIRO_E_RPC:
        if (http_status == 429) return "rate limited";
        if (http_status >= 500 && http_status <= 599) return "server error";
        return "refused";
    case SHIRO_E_MALFORMED:
    case SHIRO_E_TRUNCATED:
    case SHIRO_E_UNSUPPORTED:
    case SHIRO_E_LIMIT:
        return "bad answer";
    case SHIRO_E_STORAGE:
        return "storage";
    case SHIRO_E_PROXY:
    case SHIRO_E_PROXY_AUTH:
        return "proxy";
    case SHIRO_E_NOTFOUND:
        return "missing roots";
    default:
        return "failed";
    }
}

shiro_status shiro_warp_endpoint(const shiro_warp_identity *identity, unsigned attempt, uint32_t *ip, uint16_t *port) {
    uint32_t r;
    if (ip) *ip = 0;
    if (port) *port = 0;
    if (!identity || !ip || !port || identity->endpoint_ip == 0) return SHIRO_E_ARG;
    if (identity->port_count > SHIRO_WARP_MAX_PORTS) return SHIRO_E_ARG;
    /* a three-attempt budget must reach a second address even with four account ports */
    if (!attempt || (attempt > 1 && attempt <= identity->port_count)) {
        *ip = identity->endpoint_ip;
        *port = identity->port_count ? identity->ports[attempt ? attempt - 1 : 0] : 2408;
        if (!*port) {
            *ip = 0;
            return SHIRO_E_ARG;
        }
        return SHIRO_OK;
    }
    /* the registration service also returns 8.6.112.0:854, outside the 162.159.192 subnet */
    if (attempt == 1 && (identity->endpoint_ip >> 8) == 0xa29fc0u) {
        *ip = 0x08067000u;
        *port = 854;
        return SHIRO_OK;
    }
    if (shiro_random(&r, sizeof(r)) != SHIRO_OK) return SHIRO_E_CRYPTO;
    /* consumer WARP uses 162.159.192.0/24, keep the fallback off the failed address */
    *ip = 0xa29fc001u + r % 254u;
    if (*ip == identity->endpoint_ip) *ip = 0xa29fc001u + (r % 254u + 1u) % 254u;
    *port = 2408;
    return SHIRO_OK;
}

shiro_status shiro_warp_next_endpoint(const shiro_warp_identity *identity, shiro_warp_retry *retry, unsigned attempt, shiro_warp_path *path) {
    if (!path) return SHIRO_E_ARG;
    memset(path, 0, sizeof(*path));
    if (!identity || !retry || !identity->endpoint_ip || identity->port_count > SHIRO_WARP_MAX_PORTS) return SHIRO_E_ARG;
    if (!attempt) {
        retry->account_attempts = 0;
        /* only a new authenticated session may promote this path again */
        if (retry->preferred.ip && retry->preferred.port) {
            *path = retry->preferred;
            memset(&retry->preferred, 0, sizeof(retry->preferred));
            if (path->ip == identity->endpoint_ip) ++retry->account_attempts;
            return SHIRO_OK;
        }
    }
    /* alternate the registration endpoint with the other known WARP ingress addresses */
    if (attempt && (attempt % 2 || retry->account_attempts >= identity->port_count)) {
        static const shiro_warp_path ingress[] = {
            {0xa29fc002u, 2408, 0}, {0x08067000u, 854, 0}, {0x08067000u, 859, 0},
            {0xa29fc007u, 2408, 0}, {0xa29fc009u, 2408, 0},
            {0xa29fc001u, 2408, 0}, {0xa29fc003u, 2408, 0}
        };
        size_t count = sizeof(ingress) / sizeof(ingress[0]);
        for (size_t i = 0; i < count; ++i) {
            const shiro_warp_path *candidate = &ingress[retry->alternate++ % count];
            if (candidate->ip == identity->endpoint_ip) continue;
            *path = *candidate;
            return SHIRO_OK;
        }
        return SHIRO_E_NOTFOUND;
    }
    /* keep the cursor across retry commands, even when the budget is smaller than the port list */
    if (!identity->port_count) return shiro_warp_endpoint(identity, 0, &path->ip, &path->port);
    size_t index = retry->cursor % identity->port_count;
    retry->cursor = (index + 1) % identity->port_count;
    ++retry->account_attempts;
    return shiro_warp_endpoint(identity, index ? (unsigned)index + 1 : 0, &path->ip, &path->port);
}
