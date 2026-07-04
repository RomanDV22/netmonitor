#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <openssl/hmac.h>
#include <openssl/evp.h>
#include "jwt.h"

static const char TABLA_B64URL[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";

// ─────────────────────────────────────
//  Base64url — encode/decode sin padding
//  (distinto del base64 estandar que ya
//  usa servidor.c para Basic Auth)
// ─────────────────────────────────────
static void base64url_encode(const unsigned char *input, int len, char *output) {
    int i = 0, j = 0;
    while (i < len) {
        unsigned int a = i < len ? input[i++] : 0;
        unsigned int b = i < len ? input[i++] : 0;
        unsigned int c = i < len ? input[i++] : 0;
        unsigned int triple = (a << 16) + (b << 8) + c;

        output[j++] = TABLA_B64URL[(triple >> 18) & 0x3F];
        output[j++] = TABLA_B64URL[(triple >> 12) & 0x3F];
        output[j++] = TABLA_B64URL[(triple >> 6) & 0x3F];
        output[j++] = TABLA_B64URL[triple & 0x3F];
    }

    int sobrante = len % 3;
    if (sobrante == 1) j -= 2;
    else if (sobrante == 2) j -= 1;
    output[j] = '\0';
}

static int valor_b64url(char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '-') return 62;
    if (c == '_') return 63;
    return 0;
}

static int base64url_decode(const char *input, unsigned char *output, int max_len) {
    int len = strlen(input);
    int out_i = 0;

    for (int i = 0; i < len; i += 4) {
        int vals[4];
        int chars_validos = (len - i < 4) ? (len - i) : 4;
        for (int j = 0; j < 4; j++) {
            vals[j] = (i + j < len) ? valor_b64url(input[i + j]) : 0;
        }

        if (out_i < max_len)
            output[out_i++] = (vals[0] << 2) | (vals[1] >> 4);
        if (chars_validos > 2 && out_i < max_len)
            output[out_i++] = ((vals[1] & 0xF) << 4) | (vals[2] >> 2);
        if (chars_validos > 3 && out_i < max_len)
            output[out_i++] = ((vals[2] & 0x3) << 6) | vals[3];
    }

    return out_i;
}

// ─────────────────────────────────────
//  Generar un JWT firmado con HMAC-SHA256
// ─────────────────────────────────────
char *jwt_generar(const char *usuario, int validez_seg) {
    const char *secreto = getenv("NETMONITOR_JWT_SECRET");
    if (!secreto || strlen(secreto) == 0) {
        printf("[JWT] NETMONITOR_JWT_SECRET no configurada\n");
        return NULL;
    }

    const char header_json[] = "{\"alg\":\"HS256\",\"typ\":\"JWT\"}";

    long exp = (long)time(NULL) + validez_seg;
    char payload_json[256];
    snprintf(payload_json, sizeof(payload_json), "{\"sub\":\"%s\",\"exp\":%ld}", usuario, exp);

    char header_b64[512], payload_b64[512];
    base64url_encode((const unsigned char *)header_json, strlen(header_json), header_b64);
    base64url_encode((const unsigned char *)payload_json, strlen(payload_json), payload_b64);

    char firma_input[1024];
    snprintf(firma_input, sizeof(firma_input), "%s.%s", header_b64, payload_b64);

    unsigned char firma[EVP_MAX_MD_SIZE];
    unsigned int firma_len = 0;
    HMAC(EVP_sha256(), secreto, strlen(secreto),
         (const unsigned char *)firma_input, strlen(firma_input), firma, &firma_len);

    char firma_b64[64];
    base64url_encode(firma, firma_len, firma_b64);

    char *token = malloc(strlen(firma_input) + strlen(firma_b64) + 2);
    sprintf(token, "%s.%s", firma_input, firma_b64);
    return token;
}

// ─────────────────────────────────────
//  Validar firma y expiracion de un JWT
// ─────────────────────────────────────
int jwt_validar(const char *token, char *usuario_out, int max_len) {
    const char *secreto = getenv("NETMONITOR_JWT_SECRET");
    if (!secreto || strlen(secreto) == 0) return 0;

    char copia[1024];
    snprintf(copia, sizeof(copia), "%s", token);

    char *header_b64 = strtok(copia, ".");
    char *payload_b64 = strtok(NULL, ".");
    char *firma_b64 = strtok(NULL, ".");
    if (!header_b64 || !payload_b64 || !firma_b64) return 0;

    char firma_input[1024];
    snprintf(firma_input, sizeof(firma_input), "%s.%s", header_b64, payload_b64);

    unsigned char firma_esperada[EVP_MAX_MD_SIZE];
    unsigned int firma_esperada_len = 0;
    HMAC(EVP_sha256(), secreto, strlen(secreto),
         (const unsigned char *)firma_input, strlen(firma_input), firma_esperada, &firma_esperada_len);

    unsigned char firma_recibida[EVP_MAX_MD_SIZE];
    int firma_recibida_len = base64url_decode(firma_b64, firma_recibida, sizeof(firma_recibida));

    if ((unsigned int)firma_recibida_len != firma_esperada_len) return 0;

    // Comparacion en tiempo constante (no memcmp) para no filtrar
    // por timing en qué byte de la firma difiere.
    unsigned char difs = 0;
    for (unsigned int i = 0; i < firma_esperada_len; i++) {
        difs |= firma_esperada[i] ^ firma_recibida[i];
    }
    if (difs != 0) return 0;

    unsigned char payload_dec[512] = {0};
    int payload_len = base64url_decode(payload_b64, payload_dec, sizeof(payload_dec) - 1);
    payload_dec[payload_len] = '\0';

    char *exp_pos = strstr((char *)payload_dec, "\"exp\":");
    if (!exp_pos) return 0;
    long exp = atol(exp_pos + strlen("\"exp\":"));
    if ((long)time(NULL) >= exp) return 0;

    if (usuario_out) {
        char *sub_pos = strstr((char *)payload_dec, "\"sub\":\"");
        if (sub_pos) {
            sub_pos += strlen("\"sub\":\"");
            int i = 0;
            while (sub_pos[i] && sub_pos[i] != '"' && i < max_len - 1) {
                usuario_out[i] = sub_pos[i];
                i++;
            }
            usuario_out[i] = '\0';
        } else {
            usuario_out[0] = '\0';
        }
    }

    return 1;
}
