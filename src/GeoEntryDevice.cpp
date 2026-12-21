#include "GeoEntryDevice.h"
#include "RootCA.h"
#include <esp_system.h>
#include <time.h>

GeoEntryDevice::GeoEntryDevice(const String& wifiSSID, const String& wifiPassword, 
                               const String& apiURL, const String& deviceID, const String& userID)
    : ssid(wifiSSID), password(wifiPassword), serverURL(apiURL), deviceId(deviceID), userId(userID),
      server(80), isProvisioned(false),
      lastCheck(0), checkInterval(20000), lastSensorCheck(0), sensorCheckInterval(20000), 
      lastEventId(""), userAtHome(false),
      tvSensorActive(false), luzSensorActive(false), acSensorActive(false), cafeteraSensorActive(false),
      lastLed1Blink(0), lastLed2Blink(0), led1BlinkState(false), led2BlinkState(false),
      led1Pattern(0), led2Pattern(0) {
    
    proximityLed = nullptr;
    smartLed1 = nullptr;
    smartLed2 = nullptr;
    smartLockLed = nullptr;
}

GeoEntryDevice::~GeoEntryDevice() {
    delete proximityLed;
    delete smartLed1;
    delete smartLed2;
    delete smartLockLed;
}

void GeoEntryDevice::init() {
    Serial.begin(115200);
    Serial.println("Iniciando GeoEntry Device...");
    
    initializeLeds();
    
    loadPreferences();
    
    if (!isProvisioned) {
        startProvisioningAP();
        return;
    }
    
    WiFi.begin(ssid.c_str(), password.c_str());
    Serial.print("Conectando a WiFi");
    
    // Patrón de espera mientras conecta
    while (WiFi.status() != WL_CONNECTED) {
        delay(500);
        Serial.print(".");
        smartLed1->handle(LedCommands::TOGGLE);
    }
    
    // WiFi conectado - patrón de éxito
    smartLed1->handle(LedCommands::TURN_ON);
    smartLed2->handle(LedCommands::TURN_ON);
    delay(1000);
    smartLed1->handle(LedCommands::TURN_OFF);
    smartLed2->handle(LedCommands::TURN_OFF);
    
    Serial.println();
    Serial.println("WiFi conectado!");
    Serial.print("Dirección IP: ");
    Serial.println(WiFi.localIP());
    
    on(GeoEntryEvents::WIFI_CONNECTED);
    
    Serial.println("GeoEntry Device iniciado correctamente");
    Serial.println("Monitoreando eventos de proximidad y sensores inteligentes...");
}

void GeoEntryDevice::initializeLeds() {
    proximityLed = new Led(2, false);  // LED rojo para proximidad
    smartLed1 = new Led(4, false);     // LED verde para TV/Luz
    smartLed2 = new Led(5, false);     // LED azul para AC/Cafetera
    smartLockLed = new Led(12, false); // LED amarillo para cerradura
    
    proximityLed->turnOff(); 
    smartLed1->turnOff();
    smartLed2->turnOff();
    smartLockLed->turnOff();
} 

void GeoEntryDevice::loop() {
    if (!isProvisioned) {
        handleProvisioning();
        // Parpadeo lento del LED amarillo para indicar que está en modo Setup
        if (millis() - lastCheck >= 1000) {
            smartLockLed->toggle();
            lastCheck = millis();
        }
        return;
    }
    
    if (WiFi.status() != WL_CONNECTED) {
        on(GeoEntryEvents::WIFI_DISCONNECTED);
        reconnectWiFi();
        return;
    }
    
    // Verificar eventos de proximidad
    if (millis() - lastCheck >= checkInterval) {
        handle(GeoEntryCommands::CHECK_PROXIMITY);
        lastCheck = millis();
    }
    
    // Verificar estados de sensores
    if (millis() - lastSensorCheck >= sensorCheckInterval) {
        handle(GeoEntryCommands::CHECK_SENSORS);
        lastSensorCheck = millis();
    }
    
    // Actualizar patrones de parpadeo de LEDs inteligentes
    updateSmartLedPatterns();
    
    delay(50); // Reducido para mejor respuesta de los patrones
}

void GeoEntryDevice::on(Event event) {
    if (event == GeoEntryEvents::USER_ENTERED) {
        Serial.println("🏠 Usuario ENTRÓ a casa");
        setProximityStatus(true);
        userAtHome = true;
    } else if (event == GeoEntryEvents::USER_EXITED) {
        Serial.println("🚶 Usuario SALIÓ de casa");
        setProximityStatus(false);
        userAtHome = false;
    } else if (event == GeoEntryEvents::WIFI_CONNECTED) {
        Serial.println("📶 WiFi conectado");
        // Patrón de éxito en LEDs inteligentes
        smartLed1->blink(2, 200);
        smartLed2->blink(2, 200);
    } else if (event == GeoEntryEvents::WIFI_DISCONNECTED) {
        Serial.println("📶 WiFi desconectado");
        // Apagar LEDs inteligentes cuando no hay WiFi
        smartLed1->handle(LedCommands::TURN_OFF);
        smartLed2->handle(LedCommands::TURN_OFF);
    } else if (event == GeoEntryEvents::API_REQUEST_SUCCESS) {
        // Breve destello para indicar comunicación exitosa
    } else if (event == GeoEntryEvents::API_REQUEST_FAILED) {
        // Patrón de error
        smartLed1->blink(3, 100);
        smartLed2->blink(3, 100);
    }
}

void GeoEntryDevice::handle(Command command) {
    if (command == GeoEntryCommands::CHECK_PROXIMITY) {
        checkProximityEvents();
    } else if (command == GeoEntryCommands::CHECK_SENSORS) {
        checkSensorStates();
    } else if (command == GeoEntryCommands::RECONNECT_WIFI) {
        reconnectWiFi();
    } else if (command == GeoEntryCommands::RESET_SYSTEM) {
        ESP.restart();
    } else if (command == GeoEntryCommands::UPDATE_STATUS) {
        updateSystemStatus();
    }
}

void GeoEntryDevice::checkProximityEvents() {
    if (WiFi.status() != WL_CONNECTED) {
        return;
    }
    
    HTTPClient http;
    String url = serverURL + "proximity-events/device/" + deviceId + "?limit=5";
    
    beginRequest(http, url);
    http.addHeader("Content-Type", "application/json");
    
    Serial.println("Consultando: " + url);
    
    int httpResponseCode = http.GET();
    
    if (httpResponseCode > 0) {
        String response = http.getString();
        on(GeoEntryEvents::API_REQUEST_SUCCESS);
        processProximityEvents(response);
    } else {
        Serial.printf("Error en petición HTTP: %d\n", httpResponseCode);
        on(GeoEntryEvents::API_REQUEST_FAILED);
    }
    
    http.end();
}

void GeoEntryDevice::processProximityEvents(String jsonResponse) {
    // Aumentado a 16384 bytes para evitar el error "NoMemory" con JSONs grandes
    DynamicJsonDocument doc(16384);
    DeserializationError error = deserializeJson(doc, jsonResponse);
    
    if (error) {
        Serial.print("Error parsing JSON: ");
        Serial.println(error.c_str());
        return;
    }
    
    if (doc.is<JsonArray>()) {
        JsonArray events = doc.as<JsonArray>();
        
        if (events.size() > 0) {
            JsonObject latestEvent = events[0];
            processEvent(latestEvent);
        } else {
            Serial.println("No hay eventos de proximidad");
        }
    } else if (doc.is<JsonObject>()) {
        // Si es un solo objeto
        JsonObject event = doc.as<JsonObject>();
        processEvent(event);
    } else if (doc["data"].is<JsonArray>()) {
        // Si viene encapsulado en un objeto con campo "data"
        JsonArray events = doc["data"];
        
        for (JsonObject event : events) {
            processEvent(event);
        }
    }
}

void GeoEntryDevice::processEvent(JsonObject event) {
    String eventId = event["event_id"].as<String>();
    if (eventId.isEmpty()) {
        eventId = event["id"].as<String>();
    }
    
    String eventType = event["event_type"].as<String>();
    
    String locationName = event["home_location_name"].as<String>();
    if (locationName.isEmpty()) {
        locationName = event["location_name"].as<String>();
    }
    
    float distance = event["distance"];
    String createdAt = event["created_at"].as<String>();
    
    if (eventId == lastEventId) {
        return;
    }
    
    lastEventId = eventId;
    
    Serial.println("=== NUEVO EVENTO DE PROXIMIDAD ===");
    Serial.println("ID del evento: " + eventId);
    Serial.println("Tipo de evento: " + eventType);
    Serial.println("Ubicación: " + locationName);
    if (distance > 0) {
        Serial.println("Distancia: " + String(distance) + " metros");
    }
    if (!createdAt.isEmpty()) {
        Serial.println("Fecha: " + createdAt);
    }
    Serial.println("================================");
    
    if (eventType == "enter") {
        on(GeoEntryEvents::USER_ENTERED);
        Serial.println("🏠 USUARIO ENTRÓ A " + locationName + " - LED ROJO ENCENDIDO");
        
        // 🔥 NUEVA LÓGICA: Encender todos los sensores automáticamente
        turnOnAllSensorsOnEnter();
        
    } else if (eventType == "exit") {
        on(GeoEntryEvents::USER_EXITED);
        Serial.println("🚪 USUARIO SALIÓ DE " + locationName + " - LED ROJO APAGADO");
        
        // 🔥 NUEVA LÓGICA: Apagar todos los sensores automáticamente
        turnOffAllSensorsOnExit();
    }
    
    Serial.println("Estado del LED de Proximidad: " + String(userAtHome ? "ENCENDIDO" : "APAGADO"));
    Serial.println();
}

void GeoEntryDevice::reconnectWiFi() {
    if (WiFi.status() == WL_CONNECTED) {
        return;
    }
    
    Serial.println("Reconectando WiFi...");
    WiFi.disconnect();
    WiFi.begin(ssid.c_str(), password.c_str());
    
    int attempts = 0;
    while (WiFi.status() != WL_CONNECTED && attempts < 20) {
        delay(500);
        Serial.print(".");
        attempts++;
    }
    
    if (WiFi.status() == WL_CONNECTED) {
        on(GeoEntryEvents::WIFI_CONNECTED);
    }
}

void GeoEntryDevice::updateSystemStatus() {
    // Función mantenida para compatibilidad pero ya no usa LED de estado
    // Los LEDs inteligentes muestran ahora el estado del sistema
}

void GeoEntryDevice::checkSensorStates() {
    if (WiFi.status() != WL_CONNECTED) {
        return;
    }
    
    HTTPClient http;
    String url = rootURL() + "sensors/user/" + userId;
    
    beginRequest(http, url);
    http.addHeader("Content-Type", "application/json");
    
    Serial.println("Consultando sensores: " + url);
    
    int httpResponseCode = http.GET();
    
    if (httpResponseCode > 0) {
        String response = http.getString();
        
        processSensorStates(response);
    } else {
        Serial.printf("Error en petición de sensores: %d\n", httpResponseCode);
    }
    
    http.end();
}

void GeoEntryDevice::processSensorStates(String jsonResponse) {
    // Aumentado a 8192 bytes
    DynamicJsonDocument doc(8192);
    DeserializationError error = deserializeJson(doc, jsonResponse);
    
    if (error) {
        Serial.print("Error parsing sensors JSON: ");
        Serial.println(error.c_str());
        return;
    }
    
    // Resetear estados
    tvSensorActive = false;
    luzSensorActive = false;
    acSensorActive = false;
    cafeteraSensorActive = false;
    lockSensorActive = false;
    
    JsonArray sensors;
    if (doc.is<JsonArray>()) {
        sensors = doc.as<JsonArray>();
    } else if (doc["data"].is<JsonArray>()) {
        sensors = doc["data"];
    } else {
        Serial.println("Formato de respuesta de sensores inesperado");
        return;
    }
    
    Serial.println("=== ESTADOS DE SENSORES ===");
    for (JsonObject sensor : sensors) {
        String name = sensor["name"].as<String>();
        String type = sensor["sensor_type"].as<String>();
        bool isActive = sensor["isActive"];
        
        Serial.println("Sensor: " + name + " (" + type + ") - " + (isActive ? "ACTIVO" : "INACTIVO"));
        
        // Mapear tipos de sensores correctos de la base de datos
        if (type == "led_tv") {
            tvSensorActive = isActive;
        } else if (type == "smart_light") {
            luzSensorActive = isActive;
        } else if (type == "air_conditioner") {
            acSensorActive = isActive;
        } else if (type == "coffee_maker") {
            cafeteraSensorActive = isActive;
        } else if (type == "smart_lock") {
            lockSensorActive = isActive;
            if (isActive) {
                smartLockLed->turnOn();
            } else {
                smartLockLed->turnOff();
            }
        }
    }
    
    calculateLedPatterns();
    Serial.println("============================");
}

void GeoEntryDevice::calculateLedPatterns() {
    Serial.println("=== CALCULANDO PATRONES DE LED ===");
    Serial.println("Usuario en casa: " + String(userAtHome ? "SÍ" : "NO"));
    
    if (!userAtHome) {
        // ❌ USUARIO FUERA: Apagar todos los LEDs inteligentes
        led1Pattern = 0; // OFF
        led2Pattern = 0; // OFF
        Serial.println("🚫 Usuario fuera de casa - LEDs inteligentes DESACTIVADOS");
        Serial.println("   LED Verde: APAGADO (no importa estado de TV/Luz)");
        Serial.println("   LED Azul: APAGADO (no importa estado de AC/Cafetera)");
        Serial.println("   LED Amarillo: ENCENDIDO (Cerrada por seguridad 🔒)");
        return;
    }
    
    // ✅ USUARIO EN CASA: Activar patrones según sensores
    Serial.println("🏠 Usuario en casa - Activando automatización:");
    
    // LED Verde: TV + Luz
    led1Pattern = getLedPattern(tvSensorActive, luzSensorActive);
    Serial.println("   LED Verde (TV/Luz): " + getPatternDescription(led1Pattern, "TV", "Luz"));
    
    // LED Azul: AC + Cafetera  
    led2Pattern = getLedPattern(acSensorActive, cafeteraSensorActive);
    Serial.println("   LED Azul (AC/Cafetera): " + getPatternDescription(led2Pattern, "AC", "Cafetera"));

    // LED Amarillo: Cerradura
    Serial.println("   LED Amarillo (Cerradura): " + String(lockSensorActive ? "ENCENDIDO (Cerrada 🔒)" : "APAGADO (Abierta 🔓)"));
    
    Serial.println("=====================================");
}

int GeoEntryDevice::getLedPattern(bool sensor1, bool sensor2) {
    if (!sensor1 && !sensor2) return 0;  // Ambos apagados = LED apagado
    if (sensor1 && sensor2) return 1;     // Ambos encendidos = LED sólido
    if (sensor1 && !sensor2) return 2;    // Solo sensor1 = parpadeo lento
    if (!sensor1 && sensor2) return 3;    // Solo sensor2 = parpadeo rápido
    return 0;
}

void GeoEntryDevice::updateSmartLedPatterns() {
    unsigned long currentTime = millis();
    
    if (!userAtHome) {
        // Usuario fuera: forzar LEDs apagados
        smartLed1->setState(false);
        smartLed2->setState(false);
        return;
    }
    
    // Usuario en casa: aplicar patrones normales
    
    // Manejar LED Verde (TV/Luz)
    switch (led1Pattern) {
        case 0: // Apagado
            smartLed1->setState(false);
            break;
        case 1: // Sólido
            smartLed1->setState(true);
            break;
        case 2: // Parpadeo lento (1000ms)
            if (currentTime - lastLed1Blink >= 1000) {
                led1BlinkState = !led1BlinkState;
                smartLed1->setState(led1BlinkState);
                lastLed1Blink = currentTime;
            }
            break;
        case 3: // Parpadeo rápido (300ms)
            if (currentTime - lastLed1Blink >= 300) {
                led1BlinkState = !led1BlinkState;
                smartLed1->setState(led1BlinkState);
                lastLed1Blink = currentTime;
            }
            break;
    }
    
    // Manejar LED Azul (AC/Cafetera)
    switch (led2Pattern) {
        case 0: // Apagado
            smartLed2->setState(false);
            break;
        case 1: // Sólido
            smartLed2->setState(true);
            break;
        case 2: // Parpadeo lento (1000ms)
            if (currentTime - lastLed2Blink >= 1000) {
                led2BlinkState = !led2BlinkState;
                smartLed2->setState(led2BlinkState);
                lastLed2Blink = currentTime;
            }
            break;
        case 3: // Parpadeo rápido (300ms)
            if (currentTime - lastLed2Blink >= 300) {
                led2BlinkState = !led2BlinkState;
                smartLed2->setState(led2BlinkState);
                lastLed2Blink = currentTime;
            }
            break;
    }
}

void GeoEntryDevice::setWiFiCredentials(const String& newSSID, const String& newPassword) {
    ssid = newSSID;
    password = newPassword;
}

void GeoEntryDevice::setAPIConfiguration(const String& url, const String& deviceID) {
    serverURL = url;
    deviceId = deviceID;
}

void GeoEntryDevice::setUserConfiguration(const String& userID) {
    userId = userID;
}

void GeoEntryDevice::setCheckInterval(unsigned long interval) {
    checkInterval = interval;
}

void GeoEntryDevice::setSensorCheckInterval(unsigned long interval) {
    sensorCheckInterval = interval;
}

bool GeoEntryDevice::isUserAtHome() const {
    return userAtHome;
}

bool GeoEntryDevice::isWiFiConnected() const {
    return WiFi.status() == WL_CONNECTED;
}

String GeoEntryDevice::getLastEventId() const {
    return lastEventId;
}

void GeoEntryDevice::setProximityStatus(bool atHome) {
    if (atHome) {
        proximityLed->handle(LedCommands::TURN_ON);
    } else {
        proximityLed->handle(LedCommands::TURN_OFF);
    }
}

void GeoEntryDevice::setSmartLed1Pattern(int pattern) {
    led1Pattern = pattern;
}

void GeoEntryDevice::setSmartLed2Pattern(int pattern) {
    led2Pattern = pattern;
}

void GeoEntryDevice::turnOnAllSensorsOnEnter() {
    Serial.println("🏠 USUARIO ENTRÓ - Encendiendo todos los sensores automáticamente...");
    
    HTTPClient http;
    String url = rootURL() + "sensors/user/" + userId;
    
    beginRequest(http, url);
    http.addHeader("Content-Type", "application/json");
    
    Serial.println("📋 Consultando sensores del usuario: " + url);
    
    int httpResponseCode = http.GET();
    
    if (httpResponseCode == 200) {
        String response = http.getString();
        Serial.println("📋 Sensores obtenidos para encender: " + response);
        
        // Parsear y encender TODOS los sensores
        DynamicJsonDocument doc(2048);
        DeserializationError error = deserializeJson(doc, response);
        
        if (error) {
            Serial.print("❌ Error parsing JSON: ");
            Serial.println(error.c_str());
            http.end();
            return;
        }
        
        JsonArray sensors;
        if (doc.is<JsonArray>()) {
            sensors = doc.as<JsonArray>();
        } else if (doc["data"].is<JsonArray>()) {
            sensors = doc["data"];
        } else {
            Serial.println("❌ Formato de respuesta inesperado");
            http.end();
            return;
        }
        
        int sensorsActivated = 0;
        for (JsonObject sensor : sensors) {
            String sensorId = sensor["id"];
            String sensorType = sensor["sensor_type"];
            String sensorName = sensor["name"];
            bool isActive = sensor["isActive"];
            
            if (sensorType == "smart_lock") {
                if (isActive) {
                    // Desbloquear al entrar (isActive = false)
                    turnOffSensor(sensorId, sensorType);
                    sensorsActivated++;
                    delay(300);
                }
            } else if (!isActive) {
                // Encender este sensor
                turnOnSensor(sensorId, sensorType);
                sensorsActivated++;
                delay(300); // Esperar entre llamadas para no saturar API
            } else {
                Serial.println("✅ " + sensorName + " (" + sensorType + ") ya estaba encendido");
            }
        }
        
        if (sensorsActivated > 0) {
            Serial.println("🎉 Se encendieron " + String(sensorsActivated) + " sensores automáticamente");
            
            // Esperar un poco y consultar estados actualizados
            delay(1000);
            checkSensorStates();
        } else {
            Serial.println("ℹ️ Todos los sensores ya estaban encendidos");
        }
        
    } else {
        Serial.println("❌ Error obteniendo sensores para encender: " + String(httpResponseCode));
    }
    
    http.end();
}

void GeoEntryDevice::turnOffAllSensorsOnExit() {
    Serial.println("🚨 USUARIO SALIÓ - Apagando todos los sensores automáticamente...");
    
    HTTPClient http;
    String url = rootURL() + "sensors/user/" + userId;
    
    beginRequest(http, url);
    http.addHeader("Content-Type", "application/json");
    
    int httpResponseCode = http.GET();
    
    if (httpResponseCode == 200) {
        String response = http.getString();
        Serial.println("📋 Sensores obtenidos para apagar: " + response);
        
        // Parsear y apagar sensores activos
        DynamicJsonDocument doc(2048);
        DeserializationError error = deserializeJson(doc, response);
        
        if (error) {
            Serial.print("❌ Error parsing JSON: ");
            Serial.println(error.c_str());
            http.end();
            return;
        }
        
        JsonArray sensors;
        if (doc.is<JsonArray>()) {
            sensors = doc.as<JsonArray>();
        } else if (doc["data"].is<JsonArray>()) {
            sensors = doc["data"];
        } else {
            Serial.println("❌ Formato de respuesta inesperado");
            http.end();
            return;
        }
        
        int sensorsDeactivated = 0;
        for (JsonObject sensor : sensors) {
            String sensorId = sensor["id"];
            String sensorType = sensor["sensor_type"];
            String sensorName = sensor["name"];
            bool isActive = sensor["isActive"];
            
            if (sensorType == "smart_lock") {
                if (!isActive) {
                    // Bloquear al salir (isActive = true)
                    turnOnSensor(sensorId, sensorType);
                    sensorsDeactivated++;
                    delay(300);
                }
            } else if (isActive) {
                // Apagar este sensor
                turnOffSensor(sensorId, sensorType);
                sensorsDeactivated++;
                delay(300); // Esperar entre llamadas
            }
        }
        
        Serial.println("🔒 Se apagaron " + String(sensorsDeactivated) + " sensores por seguridad");
        
    } else {
        Serial.println("❌ Error obteniendo sensores para apagar: " + String(httpResponseCode));
    }
    
    http.end();
    
    // Actualizar estados locales inmediatamente
    tvSensorActive = false;
    luzSensorActive = false;
    acSensorActive = false;
    cafeteraSensorActive = false;
    lockSensorActive = true; // Por seguridad se asume bloqueado
    smartLockLed->turnOn();
    
    // Apagar LEDs inmediatamente
    led1Pattern = 0;
    led2Pattern = 0;
    updateSmartLedPatterns();
    
    Serial.println("🏠 Casa completamente apagada por seguridad");
}

void GeoEntryDevice::turnOnSensor(String sensorId, String sensorType) {
    Serial.println("🔌 Encendiendo sensor: " + sensorType + " (ID: " + sensorId + ")");
    
    HTTPClient http;
    String url = rootURL() + "sensors/" + sensorId + "/status";
    
    beginRequest(http, url);
    http.addHeader("Content-Type", "application/json");
    
    // Body para encender sensor
    String jsonBody = "{\"isActive\": true}";
    
    // Usar sendRequest para PATCH ya que no todos los ESP32 tienen PATCH directo
    int httpResponseCode = http.sendRequest("PATCH", jsonBody);
    
    if (httpResponseCode == 200) {
        Serial.println("✅ " + sensorType + " encendido exitosamente");
    } else {
        Serial.println("❌ Error encendiendo " + sensorType + ": " + String(httpResponseCode));
    }
    
    http.end();
}

void GeoEntryDevice::turnOffSensor(String sensorId, String sensorType) {
    Serial.println("🔌 Apagando sensor: " + sensorType + " (ID: " + sensorId + ")");
    
    HTTPClient http;
    String url = rootURL() + "sensors/" + sensorId + "/status";
    
    beginRequest(http, url);
    http.addHeader("Content-Type", "application/json");
    
    // Body para apagar sensor
    String jsonBody = "{\"isActive\": false}";
    
    // Usar sendRequest para PATCH ya que no todos los ESP32 tienen PATCH directo
    int httpResponseCode = http.sendRequest("PATCH", jsonBody);
    
    if (httpResponseCode == 200) {
        Serial.println("✅ " + sensorType + " apagado exitosamente");
    } else {
        Serial.println("❌ Error apagando " + sensorType + ": " + String(httpResponseCode));
    }
    
    http.end();
}

String GeoEntryDevice::getPatternDescription(int pattern, String sensor1, String sensor2) {
    switch(pattern) {
        case 0: return "APAGADO (" + sensor1 + "❌ " + sensor2 + "❌)";
        case 1: return "SÓLIDO (" + sensor1 + "✅ " + sensor2 + "✅)";
        case 2: return "PARPADEO LENTO (" + sensor1 + "✅ " + sensor2 + "❌)";
        case 3: return "PARPADEO RÁPIDO (" + sensor1 + "❌ " + sensor2 + "✅)";
        default: return "DESCONOCIDO";
    }
}

void GeoEntryDevice::loadPreferences() {
    preferences.begin("geoentry", false);
    
    isProvisioned = preferences.getBool("provisioned", false);
    
    if (isProvisioned) {
        ssid = preferences.getString("ssid", "");
        password = preferences.getString("password", "");
        userId = preferences.getString("userId", "");
        deviceId = preferences.getString("deviceId", "");
        apiKey = preferences.getString("apiKey", "");
        
        if (deviceId.isEmpty()) {
            deviceId = getMacAddress();
        }
        
        Serial.println("Cargando credenciales desde memoria:");
        Serial.println("SSID: " + ssid);
        Serial.println("UserID: " + userId);
        Serial.println("DeviceID: " + deviceId);
    } else {
        Serial.println("No hay credenciales guardadas. Entrando en modo AP.");
    }
    
    preferences.end();
}

String GeoEntryDevice::getMacAddress() {
    uint8_t mac[6];
    WiFi.macAddress(mac);
    char macStr[18];
    sprintf(macStr, "%02X:%02X:%02X:%02X:%02X:%02X", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    return String(macStr);
}

void GeoEntryDevice::startProvisioningAP() {
    String apSSID = "GeoEntry-" + getMacAddress().substring(12, 17);
    apSSID.replace(":", "");
    
    Serial.println("Iniciando Access Point: " + apSSID);
    
    WiFi.mode(WIFI_AP);
    String setupPassword = getOrCreateSetupPassword();
    WiFi.softAP(apSSID.c_str(), setupPassword.c_str());
    Serial.println("Red de configuración: " + apSSID);
    Serial.println("Contraseña de configuración: " + setupPassword);
    
    Serial.print("IP del AP: ");
    Serial.println(WiFi.softAPIP());
    
    smartLockLed->turnOn();
    
    setupProvisioningEndpoints();
    server.begin();
    Serial.println("Servidor web de aprovisionamiento iniciado (192.168.4.1)");
}

void GeoEntryDevice::setupProvisioningEndpoints() {
    server.on("/api/provision", HTTP_POST, [this]() {
        
        if (server.hasArg("plain") == false) {
            server.send(400, "application/json", "{\"error\":\"Body is required\"}");
            return;
        }
        
        String body = server.arg("plain");
        DynamicJsonDocument doc(1024);
        DeserializationError error = deserializeJson(doc, body);
        
        if (error) {
            server.send(400, "application/json", "{\"error\":\"Invalid JSON\"}");
            return;
        }
        
        String newSsid = doc["ssid"] | "";
        String newPassword = doc["password"] | "";
        String newUserId = doc["userId"] | "";
        String newDeviceId = doc["deviceId"] | "";
        String newApiKey = doc["apiKey"] | "";
        
        if (newSsid.isEmpty() || newUserId.isEmpty()) {
            server.send(400, "application/json", "{\"error\":\"SSID and UserID are required\"}");
            return;
        }
        
        if (newApiKey.length() < 20) {
            server.send(400, "application/json", "{\"error\":\"apiKey is required\"}");
            return;
        }

        if (newDeviceId.isEmpty()) {
            newDeviceId = getMacAddress();
        }
        
        preferences.begin("geoentry", false);
        preferences.putString("ssid", newSsid);
        preferences.putString("password", newPassword);
        preferences.putString("userId", newUserId);
        preferences.putString("deviceId", newDeviceId);
        preferences.putString("apiKey", newApiKey);
        preferences.putBool("provisioned", true);
        preferences.end();
        
        server.send(200, "application/json", "{\"status\":\"success\",\"message\":\"Provisioned successfully, restarting...\"}");
        
        Serial.println("Dispositivo provisionado. Reiniciando en 2 segundos...");
        delay(2000);
        ESP.restart();
    });
    
    
    server.onNotFound([this]() {
        server.send(404, "text/plain", "Not Found");
    });
}

void GeoEntryDevice::handleProvisioning() {
    server.handleClient();
}

void GeoEntryDevice::forceProvisioning(const String& wifiSSID, const String& wifiPassword, const String& apiURL, const String& deviceID, const String& userID, const String& apiKeyValue) {
    this->apiKey = apiKeyValue;
    this->ssid = wifiSSID;
    this->password = wifiPassword;
    this->serverURL = apiURL;
    this->deviceId = deviceID;
    this->userId = userID;
    this->isProvisioned = true;
    
    preferences.begin("geoentry", false);
    preferences.putString("ssid", ssid);
    preferences.putString("password", password);
    preferences.putString("userId", userId);
    preferences.putString("deviceId", deviceId);
    preferences.putString("apiKey", apiKey);
    preferences.putBool("provisioned", true);
    preferences.end();
    
    Serial.println("\n[!] BYPASS: Credenciales inyectadas forzosamente en memoria y en las variables de clase.");
}

// ---------------------------------------------------------------------------
// Seguridad de red
// ---------------------------------------------------------------------------

// URL del edge sin el prefijo /api/v1/ (los endpoints de sensores cuelgan de la raiz)
String GeoEntryDevice::rootURL() const {
    String root = serverURL;
    if (root.endsWith("api/v1/")) {
        root.remove(root.length() - 7);
    }
    if (!root.endsWith("/")) {
        root += "/";
    }
    return root;
}

// Para validar el certificado TLS el reloj debe estar en hora (NTP)
void GeoEntryDevice::ensureClock() {
    if (time(nullptr) > 1700000000) {
        return;
    }
    configTime(0, 0, "pool.ntp.org", "time.google.com");
    for (int i = 0; i < 20 && time(nullptr) <= 1700000000; i++) {
        delay(500);
    }
}

// Prepara una peticion HTTPS autenticada con las credenciales del dispositivo
void GeoEntryDevice::beginRequest(HTTPClient& http, const String& url) {
#if USE_WOKWI_SIMULATOR
    // SOLO simulador: Wokwi no garantiza reloj ni cadena de confianza. Nunca en hardware real.
    secureClient.setInsecure();
#else
    ensureClock();
    secureClient.setCACert(ISRG_ROOT_X1);
#endif
    http.setTimeout(8000);
    http.begin(secureClient, url);
    http.addHeader("Content-Type", "application/json");
    http.addHeader("X-Device-ID", deviceId);
    http.addHeader("X-API-Key", apiKey);
}

// Contrasena WPA2 del punto de acceso de configuracion: aleatoria, generada una vez y
// guardada en memoria. Solo se muestra por el monitor serie del propio dispositivo.
String GeoEntryDevice::getOrCreateSetupPassword() {
    preferences.begin("geoentry", false);
    String pw = preferences.getString("setupPw", "");
    if (pw.length() < 8) {
        const char alphabet[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
        pw = "";
        for (int i = 0; i < 10; i++) {
            pw += alphabet[esp_random() % (sizeof(alphabet) - 1)];
        }
        preferences.putString("setupPw", pw);
    }
    preferences.end();
    return pw;
}

