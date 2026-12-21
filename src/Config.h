#pragma once

// ---------------------------------------------------------------------------
// Configuración de compilación. Se sobreescribe con build_flags (platformio.ini)
// ---------------------------------------------------------------------------

// 1 = simulador Wokwi (sin verificar TLS, credenciales inyectadas por código).
// 0 = ESP32 real (TLS verificado contra ISRG Root X1; aprovisionamiento por AP con contraseña).
#ifndef USE_WOKWI_SIMULATOR
#define USE_WOKWI_SIMULATOR 0
#endif

// URL base del edge, con "/api/v1/" al final.
#ifndef GEOENTRY_API_URL
#define GEOENTRY_API_URL "https://geoentry-edge-production.up.railway.app/api/v1/"
#endif
