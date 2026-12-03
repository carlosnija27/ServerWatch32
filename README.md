# ServerWatch32

Monitor de servidores basado en programación dirigida por eventos sobre un ESP32-S3
(PlatformIO + Arduino + FreeRTOS). Vigila servidores de la red local y también
servidores remotos por Internet (ver `docs/servidores-remotos.md`).

## Estado

- [ ] Fase 1. Entorno (VS Code + PlatformIO + GitHub)
- [ ] Fase 2. WiFi y eventos de conexión
- [ ] Fase 3. Servidores de prueba (VirtualBox + Ubuntu Server)
- [ ] Fase 4. Monitor TCP / HTTP / HTTPS
- [ ] Fase 5. Framework de eventos
- [ ] Fase 6. Tareas FreeRTOS, temporizadores y máquinas de estados
- [ ] Fase 7. Servidor web y API REST
- [ ] Fase 8. Dashboard web
- [ ] Fase 9. Persistencia con LittleFS
- [ ] Fase 10. Pruebas y documentación

## Configuración

Copia `include/secrets.example.h` como `include/secrets.h` y pon tu WiFi.
