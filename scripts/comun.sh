#!/bin/bash
# ─────────────────────────────────────────────
#  comun.sh — Configuración compartida por los scripts
#  No se ejecuta solo: los demás scripts lo cargan con "source"
# ─────────────────────────────────────────────

# Raíz del proyecto: la carpeta que contiene scripts/, esté donde esté el repo
PROYECTO="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

# Variables locales (conexión a la DB, credenciales del servidor) desde .env, si existe.
# Formato CLAVE=valor, una por línea. Una variable que ya esté definida en el entorno
# tiene prioridad: así se puede probar con otro valor sin tocar .env
#   NETMONITOR_DB_NAME=otra_base ./scripts/reporte.sh
if [ -f "$PROYECTO/.env" ]; then
    while IFS= read -r linea || [ -n "$linea" ]; do
        case "$linea" in ''|'#'*) continue ;; esac
        clave="${linea%%=*}"
        valor="${linea#*=}"
        [[ "$clave" =~ ^[A-Za-z_][A-Za-z0-9_]*$ ]] || continue
        # Quitar comillas que envuelvan el valor
        if [[ "$valor" =~ ^\"(.*)\"$ || "$valor" =~ ^\'(.*)\'$ ]]; then
            valor="${BASH_REMATCH[1]}"
        fi
        [ -z "${!clave+x}" ] && export "$clave=$valor"
    done < "$PROYECTO/.env"
    unset linea clave valor
fi

# Conexión a PostgreSQL: mismas variables y valores por defecto que db.c
DB_HOST="${NETMONITOR_DB_HOST:-localhost}"
DB_NAME="${NETMONITOR_DB_NAME:-netmonitor_dev}"
DB_USER="${NETMONITOR_DB_USER:-claude}"

# Contraseña opcional: si no está, psql y pg_dump usan ~/.pgpass
# (o ninguna, si DB_HOST es el socket Unix con autenticación peer)
if [ -n "$NETMONITOR_DB_PASS" ]; then
    export PGPASSWORD="$NETMONITOR_DB_PASS"
fi

# Carpetas de salida
DIR_BACKUPS="${NETMONITOR_BACKUP_DIR:-$PROYECTO/backups}"
DIR_REPORTES="${NETMONITOR_REPORT_DIR:-$PROYECTO/reportes}"

# psql con la conexión del proyecto
db_psql() {
    psql -h "$DB_HOST" -U "$DB_USER" -d "$DB_NAME" "$@"
}
