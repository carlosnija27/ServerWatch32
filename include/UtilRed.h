#pragma once
// Utilidades de red sin dependencias de Arduino (se pueden probar aisladas).

#include <stdint.h>
#include <stdio.h>
#include <string.h>

namespace utilred {

// Intenta leer una IPv4 "a.b.c.d". Devuelve false si no lo es.
inline bool analizarIPv4(const char* s, uint8_t salida[4]) {
    unsigned a, b, c, d;
    char extra;
    if (sscanf(s, "%u.%u.%u.%u%c", &a, &b, &c, &d, &extra) != 4) return false;
    if (a > 255 || b > 255 || c > 255 || d > 255) return false;
    salida[0] = a; salida[1] = b; salida[2] = c; salida[3] = d;
    return true;
}

// ¿El host está en nuestra red local (no necesita Internet para llegar)?
// IPs privadas (RFC 1918), enlace local, loopback y nombres .local (mDNS).
inline bool esHostLocal(const char* host) {
    uint8_t ip[4];
    if (analizarIPv4(host, ip)) {
        if (ip[0] == 10) return true;
        if (ip[0] == 172 && ip[1] >= 16 && ip[1] <= 31) return true;
        if (ip[0] == 192 && ip[1] == 168) return true;
        if (ip[0] == 169 && ip[1] == 254) return true;
        if (ip[0] == 127) return true;
        if (ip[0] == 100 && ip[1] >= 64 && ip[1] <= 127) return true;  // CGNAT / Tailscale
        return false;
    }
    size_t n = strlen(host);
    return n > 6 && strcmp(host + n - 6, ".local") == 0;
}

// Validación de un nombre de host o IP introducido por el usuario.
inline bool esHostValido(const char* host) {
    size_t n = strlen(host);
    if (n == 0 || n > 63) return false;
    for (size_t i = 0; i < n; i++) {
        char c = host[i];
        bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                  (c >= '0' && c <= '9') || c == '.' || c == '-';
        if (!ok) return false;
    }
    return host[0] != '.' && host[0] != '-' && host[n - 1] != '.' && host[n - 1] != '-';
}

}  // namespace utilred
