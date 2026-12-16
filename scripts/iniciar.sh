#!/bin/bash
# ─────────────────────────────────────
#  iniciar.sh — Levanta todo NetMonitor
# ─────────────────────────────────────

. "$(dirname "${BASH_SOURCE[0]}")/comun.sh"

echo "━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━"
echo "  NetMonitor — Iniciando..."
echo "━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━"

# 1. PostgreSQL (solo pide sudo si no está corriendo)
echo ""
echo "[ 1/3 ] PostgreSQL..."
if ! pg_isready -h "$DB_HOST" -q; then
    sudo service postgresql start > /dev/null 2>&1
fi

if pg_isready -h "$DB_HOST" -q; then
    echo "  ✓ PostgreSQL corriendo"
else
    echo "  ✗ Error al iniciar PostgreSQL"
    exit 1
fi

# 2. Verificar binarios compilados
echo ""
echo "[ 2/3 ] Verificando binarios..."

cd "$PROYECTO" || exit 1

if [ ! -f "netmonitor" ] || [ ! -f "captura" ] || [ ! -f "scanner" ] || [ ! -f "servidor" ]; then
    echo "  Compilando..."
    make
    if [ $? -ne 0 ]; then
        echo "  ✗ Error al compilar"
        exit 1
    fi
fi
echo "  ✓ Binarios listos"

# 3. Backup automático al iniciar
echo ""
echo "[ 3/3 ] Backup automático..."
"$PROYECTO/scripts/backup.sh" > /dev/null 2>&1
if [ $? -eq 0 ]; then
    echo "  ✓ Backup realizado"
else
    echo "  ⚠ Backup falló — continuando igual"
fi

# captura necesita permisos de red (libpcap).
# Con capabilities corre como tu usuario y usa la misma conexión a la DB que el resto;
# sin ellas corre con sudo, conservando las variables NETMONITOR_DB_* y NETMONITOR_IFACE.
iniciar_captura() {
    if command -v getcap > /dev/null && getcap "$PROYECTO/captura" | grep -q cap_net_raw; then
        "$PROYECTO/captura"
    else
        echo "  (captura no tiene permisos de red: se ejecuta con sudo)"
        echo "  Para no necesitar sudo: sudo setcap cap_net_raw,cap_net_admin+eip $PROYECTO/captura"
        sudo --preserve-env=NETMONITOR_DB_HOST,NETMONITOR_DB_NAME,NETMONITOR_DB_USER,NETMONITOR_DB_PASS,NETMONITOR_IFACE \
            "$PROYECTO/captura"
    fi
}

# Menú de inicio
echo ""
echo ""
echo "================================"
echo "  Sistema listo. Que iniciamos?"
while true; do
echo "================================"
echo "  1. Menu principal (netmonitor)"
echo "  2. Captura de paquetes"
echo "  3. Scanner de red"
echo "  4. Servidor HTTP"
echo "  5. Reporte de trafico"
echo "  6. Salir"
echo "================================"
printf "  Opcion: "
read -r opcion

case $opcion in
    1) "$PROYECTO/netmonitor" ;;
    2) iniciar_captura ;;
    3) "$PROYECTO/scanner" ;;
    4) "$PROYECTO/servidor" ;;
    5) "$PROYECTO/scripts/reporte.sh" ;;
    6) echo "Saliendo..."; exit 0 ;;
    *) echo "Opcion invalida"; exit 1 ;;
esac
echo ""
echo "Presiona Enter para continuar..."
read -r
done
