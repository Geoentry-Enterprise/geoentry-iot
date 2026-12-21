#pragma once
// Copia este archivo a src/secrets.h (que NO se sube a git) y rellénalo.
// Solo lo usa el entorno "wokwi" (simulador). En hardware real el dispositivo
// recibe su API key de la app móvil durante el aprovisionamiento.
//
// 1) Inicia sesión en la app/API y genera la clave del dispositivo:
//      POST <REST>/api/devices/<deviceId>/api-key      (con tu token de Supabase)
// 2) Pega aquí el valor de "api_key". Se muestra una sola vez.
#define WOKWI_API_KEY "pega-aqui-la-api-key"
