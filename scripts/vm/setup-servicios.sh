#!/usr/bin/env bash
# ServerWatch32 - Fase 3
# Instala y configura en Ubuntu Server los servicios que monitorizará el ESP32:
#   Apache (80), SSH (22) y MySQL (3306).
#
# Uso (dentro de la VM):  sudo bash setup-servicios.sh
set -euo pipefail

if [[ $EUID -ne 0 ]]; then
    echo "Ejecuta este script con sudo" >&2
    exit 1
fi

echo "==> Actualizando paquetes"
apt-get update -y

echo "==> Instalando Apache, OpenSSH y MySQL"
DEBIAN_FRONTEND=noninteractive apt-get install -y apache2 openssh-server mysql-server iproute2

echo "==> Página de salud para las comprobaciones HTTP"
cat > /var/www/html/health <<'EOF'
OK
EOF

echo "==> MySQL: escuchar en todas las interfaces (por defecto solo 127.0.0.1)"
# Sin esto el ESP32 vería el puerto 3306 cerrado aunque MySQL esté funcionando.
MYSQL_CONF=/etc/mysql/mysql.conf.d/mysqld.cnf
if grep -qE '^\s*bind-address' "$MYSQL_CONF"; then
    sed -i -E 's/^\s*bind-address\s*=.*/bind-address = 0.0.0.0/' "$MYSQL_CONF"
else
    printf '\n[mysqld]\nbind-address = 0.0.0.0\n' >> "$MYSQL_CONF"
fi

echo "==> Habilitando servicios al arranque"
systemctl enable --now apache2 ssh mysql
systemctl restart mysql

if command -v ufw >/dev/null && ufw status | grep -q "Status: active"; then
    echo "==> Abriendo puertos en el cortafuegos (ufw)"
    ufw allow 22/tcp
    ufw allow 80/tcp
    ufw allow 3306/tcp
fi

echo
echo "==> Listo. IP de esta máquina (ponla en include/secrets.h como VM_HOST):"
hostname -I
echo
ss -tlnp | grep -E ':(22|80|3306)\s' || true
