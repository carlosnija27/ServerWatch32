# Fase 3. Servidores de prueba

Montamos una máquina virtual con Ubuntu Server que ofrece los servicios que
monitorizará el ESP32-S3.

| Servicio | Puerto | Comprobación del ESP32         |
| -------- | ------ | ------------------------------ |
| Apache   | 80     | HTTP `GET /health` → `200 OK`  |
| SSH      | 22     | TCP (puerto abierto)           |
| MySQL    | 3306   | TCP (puerto abierto)           |

## 1. Crear la máquina virtual

1. Descarga la ISO de **Ubuntu Server 24.04 LTS** desde ubuntu.com.
2. En VirtualBox: *Nueva* → nombre `serverwatch-vm`, tipo Linux, Ubuntu (64-bit).
   - 2 GB de RAM, 2 CPU, disco de 20 GB es suficiente.
   - Marca *Omitir instalación desatendida* para elegir tú las opciones.
3. **Red → Adaptador 1 → Conectado a: Adaptador puente** y elige la tarjeta con
   la que tu PC sale a Internet (la WiFi o la Ethernet). Así la VM recibe una IP
   de tu router, en la misma red que el ESP32.
4. Arranca la VM e instala Ubuntu. En el instalador marca **Install OpenSSH server**.

> **Si el adaptador puente no funciona** (redes de universidad o residencia que
> bloquean varias IPs por puerto, o WiFi que no lo admite): usa *NAT* con
> redirección de puertos (VirtualBox → Red → Avanzado → Reenvío de puertos:
> 8080→80, 2222→22, 3306→3306) y en el ESP32 pon la IP de tu PC con esos
> puertos. Tendrás que permitirlos en el Firewall de Windows.

## 2. Instalar los servicios

Copia `scripts/vm/` a la VM (por ejemplo con `scp` o clonando el repositorio) y ejecuta:

```bash
sudo bash scripts/vm/setup-servicios.sh
```

El script instala Apache, OpenSSH y MySQL, crea `/health` para la comprobación
HTTP, hace que **MySQL escuche en la red** (por defecto solo escucha en
`127.0.0.1` y el ESP32 lo vería caído) y al final muestra la IP de la VM.

Apunta esa IP: va en `include/secrets.h` como `VM_HOST`.

## 3. Comprobar desde el PC

En PowerShell (cambia la IP):

```powershell
Test-NetConnection 192.168.1.10 -Port 80
Test-NetConnection 192.168.1.10 -Port 22
Test-NetConnection 192.168.1.10 -Port 3306
```

Las tres deben mostrar `TcpTestSucceeded : True`.

## 4. Provocar fallos

`scripts/vm/caos.sh` sirve para las pruebas de las fases 4, 6 y 10:

```bash
sudo bash caos.sh caer apache        # SERVIDOR_CAIDO
sudo bash caos.sh levantar apache    # SERVIDOR_RECUPERADO
sudo bash caos.sh parpadeo mysql 15  # caída corta (prueba de falsas alarmas)
sudo bash caos.sh latencia 300       # LATENCIA_ALTA
sudo bash caos.sh sin-latencia
bash caos.sh estado
```

## 5. Simular un servidor en otra red

Para probar la monitorización de servidores remotos sin tener uno:

- Publica el Apache de la VM en Internet con un túnel gratuito, por ejemplo
  `ngrok http 80` o `cloudflared tunnel --url http://localhost:80` dentro de la VM.
- Te dará una URL `https://...` pública: añádela al monitor como servidor HTTPS.
- Además, sitios públicos como `example.com` (HTTPS 443) sirven de referencia.

Ver también [servidores-remotos.md](servidores-remotos.md).
