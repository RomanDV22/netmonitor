#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pcap.h>
#include <netinet/ip.h>
#include <netinet/tcp.h>
#include <netinet/udp.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include "db.h"

// ─────────────────────────────────────
//  Callback — se ejecuta por cada paquete capturado
// ─────────────────────────────────────
void procesar_paquete(u_char *args,
                      const struct pcap_pkthdr *header,
                      const u_char *packet) {

    PGconn *conn = (PGconn *)args;

    // Descartar paquetes truncados antes de castear el header IP
    if (header->caplen < 14 + sizeof(struct ip)) {
        printf("[WARN] Paquete truncado, se ignora (%d bytes capturados)\n", header->caplen);
        return;
    }

    // Saltar header Ethernet (14 bytes)
    struct ip *ip_header = (struct ip *)(packet + 14);

    char ip_origen[16];
    char ip_destino[16];
    char protocolo[10];
    char tamanio[10];
    int  puerto_origen  = 0;
    int  puerto_destino = 0;

    // Extraer IPs
    strncpy(ip_origen,  inet_ntoa(ip_header->ip_src), 15);
    strncpy(ip_destino, inet_ntoa(ip_header->ip_dst), 15);
    snprintf(tamanio, sizeof(tamanio), "%d", header->len);

    // Identificar protocolo y puertos
    switch (ip_header->ip_p) {
        case IPPROTO_TCP: {
            if (header->caplen < 14 + ip_header->ip_hl * 4 + sizeof(struct tcphdr)) {
                printf("[WARN] Paquete TCP truncado, se ignora\n");
                return;
            }
            struct tcphdr *tcp = (struct tcphdr *)
                (packet + 14 + ip_header->ip_hl * 4);
            puerto_origen  = ntohs(tcp->source);
            puerto_destino = ntohs(tcp->dest);
            snprintf(protocolo, sizeof(protocolo), "TCP");
            break;
        }
        case IPPROTO_UDP: {
            if (header->caplen < 14 + ip_header->ip_hl * 4 + sizeof(struct udphdr)) {
                printf("[WARN] Paquete UDP truncado, se ignora\n");
                return;
            }
            struct udphdr *udp = (struct udphdr *)
                (packet + 14 + ip_header->ip_hl * 4);
            puerto_origen  = ntohs(udp->source);
            puerto_destino = ntohs(udp->dest);
            snprintf(protocolo, sizeof(protocolo), "UDP");
            break;
        }
        case IPPROTO_ICMP:
            snprintf(protocolo, sizeof(protocolo), "ICMP");
            break;
        default:
            snprintf(protocolo, sizeof(protocolo), "OTRO");
            break;
    }

    // Mostrar en pantalla
    printf("[%s] %s:%d → %s:%d (%s bytes)\n",
           protocolo,
           ip_origen,  puerto_origen,
           ip_destino, puerto_destino,
           tamanio);

    // Guardar en la DB
    char p_origen_str[10], p_destino_str[10];
    snprintf(p_origen_str,  sizeof(p_origen_str),  "%d", puerto_origen);
    snprintf(p_destino_str, sizeof(p_destino_str), "%d", puerto_destino);

    const char *params[6] = {
        protocolo,
        ip_origen,
        ip_destino,
        p_origen_str,
        p_destino_str,
	tamanio
    };

    PGresult *res = PQexecParams(conn,
        "INSERT INTO trafico "
        "(protocolo, ip_origen, ip_destino, puerto_origen, puerto_destino, tamanio) "
        "VALUES ($1, $2, $3, $4, $5, $6)",
        6, NULL, params, NULL, NULL, 0
    );

    PQclear(res);
}

// ─────────────────────────────────────
//  Elegir la interfaz de captura
// ─────────────────────────────────────
static int tiene_ipv4(const pcap_if_t *dispositivo) {
    for (const pcap_addr_t *a = dispositivo->addresses; a != NULL; a = a->next) {
        if (a->addr != NULL && a->addr->sa_family == AF_INET) {
            return 1;
        }
    }
    return 0;
}

// Devuelve la primera interfaz que no sea loopback, esté activa y tenga IPv4
// (por ejemplo eth0 en WSL, wlp3s0 o enp0s25 en Linux nativo).
// El resultado se libera con free(). Si no hay ninguna, devuelve NULL y deja el motivo en errbuf.
static char *detectar_interfaz(char *errbuf) {
    pcap_if_t *dispositivos;
    char *elegida = NULL;

    if (pcap_findalldevs(&dispositivos, errbuf) == PCAP_ERROR) {
        return NULL;
    }

    for (pcap_if_t *d = dispositivos; d != NULL; d = d->next) {
        if (d->flags & PCAP_IF_LOOPBACK) continue;
        if (!(d->flags & PCAP_IF_UP) || !(d->flags & PCAP_IF_RUNNING)) continue;
        if (!tiene_ipv4(d)) continue;

        elegida = strdup(d->name);
        break;
    }

    if (elegida == NULL) {
        snprintf(errbuf, PCAP_ERRBUF_SIZE, "no hay ninguna interfaz activa con IPv4");
    }

    pcap_freealldevs(dispositivos);
    return elegida;
}

// ─────────────────────────────────────
//  Main
//  Uso: ./captura [interfaz]
//  Interfaz: argumento > variable NETMONITOR_IFACE > autodetección
// ─────────────────────────────────────
int main(int argc, char *argv[]) {
    char errbuf[PCAP_ERRBUF_SIZE];
    char *interfaz;
    const char *iface_env = getenv("NETMONITOR_IFACE");

    if (argc > 1 && (strcmp(argv[1], "-h") == 0 || strcmp(argv[1], "--help") == 0)) {
        printf("Uso: %s [interfaz]\n", argv[0]);
        printf("  Sin argumento usa NETMONITOR_IFACE o, si no está definida,\n");
        printf("  la primera interfaz activa con IPv4. Ver interfaces: ip -br link\n");
        return 0;
    }

    // Elegir interfaz
    if (argc > 1) {
        interfaz = strdup(argv[1]);
    } else if (iface_env != NULL && iface_env[0] != '\0') {
        interfaz = strdup(iface_env);
    } else {
        interfaz = detectar_interfaz(errbuf);
        if (interfaz == NULL) {
            printf("Error al elegir interfaz: %s\n", errbuf);
            printf("  Indicala a mano: %s <interfaz>  (ver: ip -br link)\n", argv[0]);
            return 1;
        }
    }

    // Conectar a la DB
    PGconn *conn = conectar();
    printf("✓ Conectado a la DB\n");

    // Abrir la interfaz para captura
    pcap_t *handle = pcap_open_live(interfaz, BUFSIZ, 1, 1000, errbuf);
    if (handle == NULL) {
        printf("Error al abrir interfaz %s: %s\n", interfaz, errbuf);
        printf("  Ver interfaces disponibles: ip -br link\n");
        free(interfaz);
        desconectar(conn);
        return 1;
    }

    // procesar_paquete() asume encabezado Ethernet de 14 bytes.
    // Las placas WiFi en modo normal también se presentan como Ethernet;
    // "any", túneles y VPN usan otro encabezado y darían datos basura.
    int enlace = pcap_datalink(handle);
    if (enlace != DLT_EN10MB) {
        const char *nombre_enlace = pcap_datalink_val_to_name(enlace);
        printf("Error: %s no es una interfaz Ethernet/WiFi (tipo de enlace %s)\n",
               interfaz, nombre_enlace ? nombre_enlace : "desconocido");
        pcap_close(handle);
        free(interfaz);
        desconectar(conn);
        return 1;
    }

    printf("✓ Capturando en %s...\n", interfaz);
    printf("  Presioná Ctrl+C para detener\n\n");

    // Filtrar solo tráfico IP
    struct bpf_program fp;
    pcap_compile(handle, &fp, "ip", 0, PCAP_NETMASK_UNKNOWN);
    pcap_setfilter(handle, &fp);

    // Capturar indefinidamente
    pcap_loop(handle, 0, procesar_paquete, (u_char *)conn);

    pcap_close(handle);
    free(interfaz);
    desconectar(conn);
    return 0;
}
