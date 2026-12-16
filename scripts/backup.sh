#!/bin/bash
# ─────────────────────────────────────
#  backup.sh — Backup de la DB de NetMonitor
# ─────────────────────────────────────

. "$(dirname "${BASH_SOURCE[0]}")/comun.sh"

FECHA=$(date +%Y%m%d_%H%M%S)
ARCHIVO="$DIR_BACKUPS/netmonitor_$FECHA.sql"
MANTENER=5

# Crear directorio si no existe
mkdir -p "$DIR_BACKUPS"

echo "━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━"
echo "  NetMonitor — Backup DB"
echo "━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━"
echo "Fecha    : $FECHA"
echo "Base     : $DB_NAME (usuario $DB_USER)"
echo "Archivo  : $ARCHIVO"
echo ""

# Ejecutar backup
pg_dump -h "$DB_HOST" -U "$DB_USER" "$DB_NAME" > "$ARCHIVO"

# Verificar si fue exitoso
if [ $? -eq 0 ]; then
    TAMANIO=$(du -sh "$ARCHIVO" | cut -f1)
    echo "✓ Backup exitoso"
    echo "  Tamaño : $TAMANIO"
else
    # No dejar un archivo vacío o incompleto: contaría como backup en la rotación
    rm -f "$ARCHIVO"
    echo "✗ Error en el backup"
    exit 1
fi

# Mantener solo los últimos $MANTENER backups.
# Se ordena por nombre (netmonitor_AAAAMMDD_HHMMSS.sql), no por fecha de modificación:
# después de un git clone todos los archivos tienen la misma fecha.
ls -1 "$DIR_BACKUPS"/netmonitor_*.sql 2>/dev/null | sort -r | tail -n +$((MANTENER + 1)) | while read -r viejo; do
    rm -f -- "$viejo"
    echo "  Backup antiguo eliminado: $(basename "$viejo")"
done

echo ""
echo "Backups disponibles:"
ls -lh "$DIR_BACKUPS"/netmonitor_*.sql
echo "━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━"
