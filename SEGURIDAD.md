# Seguridad del firmware

## Dos entornos de compilación

| Entorno | Comando | Para qué | TLS |
|---|---|---|---|
| `esp32dev` | `pio run -e esp32dev` | ESP32 real | **Verificado** contra ISRG Root X1 (Let's Encrypt), con reloj NTP |
| `wokwi` | `pio run -e wokwi` | Simulador Wokwi | Sin verificar. **Nunca** en hardware real |

`wokwi.toml` apunta al binario del entorno `wokwi`.

## Cómo se autentica el dispositivo
Cada petición al edge lleva `X-Device-ID` y `X-API-Key`. La clave la emite el REST
(`POST /api/devices/:id/api-key`, solo el dueño) y en la base de datos solo existe su hash.
Si se pierde o se filtra, se rota desde la app y la anterior deja de funcionar.

## Aprovisionamiento (hardware real)
1. La app móvil, con internet, pide la API key del dispositivo.
2. Enciende el ESP32. Crea la red WiFi `GeoEntry-XXXX` **protegida con contraseña WPA2**.
   La contraseña es aleatoria, se genera una vez y **solo aparece en el monitor serie** del propio dispositivo
   (`Contraseña de configuración: ...`).
3. Conecta el teléfono a esa red e introduce el WiFi de casa en la app. La app envía `ssid`, `password`,
   `userId`, `deviceId` y `apiKey` a `http://192.168.4.1/api/provision`.
4. El dispositivo guarda todo en su memoria (NVS) y se reinicia.

El endpoint de aprovisionamiento ya no envía cabeceras CORS ni responde a `OPTIONS`: lo usa la app nativa,
no páginas web, y así una web maliciosa no puede intentar configurar el dispositivo.

## Simulador Wokwi
1. Copia `src/secrets.example.h` a `src/secrets.h` (está en `.gitignore`).
2. Genera la API key del dispositivo de pruebas con el REST y pégala en `WOKWI_API_KEY`.
3. `pio run -e wokwi` y abre `diagram.json`.

## Cambiar de servidor
La URL del edge es la macro `GEOENTRY_API_URL` (`src/Config.h`). Para otro entorno, añade en `platformio.ini`:
```
build_flags = -DGEOENTRY_API_URL=\"https://otro-edge.example.com/api/v1/\"
```
Si cambia la autoridad que firma el certificado, actualiza `src/RootCA.h`.

## Pendiente conocido
- El firmware usa ~87 % de la flash con TLS: poco margen. Si se agregan funciones, cambiar el esquema de
  particiones (`board_build.partitions = huge_app.csv`).
- Se mantiene la lógica "al entrar, desbloquear; al salir, bloquear" de la cerradura. Ahora solo el propietario
  autenticado puede generar los eventos que la disparan, pero sigue siendo una decisión de producto sensible.
- Los `delay()` bloqueantes del bucle principal siguen sin refactorizar.
- No se ha probado en hardware real: solo compila (CI) y la cadena TLS se validó con OpenSSL.
