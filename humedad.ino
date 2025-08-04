/*
 * ESP32 - Sistema de Riego Automático con Servidor Web
 * 
 * Descripción:
 * - Se conecta a una red WiFi.
 * - Levanta un servidor web en la IP local del ESP32.
 * - Muestra una interfaz web para monitorear y controlar el sistema.
 * - Lee un sensor de humedad del suelo.
 * - Muestra un árbol cuyo color cambia según la humedad.
 * - Permite el control manual de un relé (bomba de agua).
 * - Permite programar dos horarios de riego diarios y su duración.
 * - Usa NTP para obtener la hora actual y ejecutar el riego programado.
 * 
 * Adaptado por un asistente de IA para un proyecto de riego.
 * Basado en el ejemplo original de servidor HTTP de Wokwi.
*/

#include <WiFi.h>
#include <WebServer.h>
#include <WiFiUdp.h>
#include <NTPClient.h>

// --- CONFIGURACIÓN WIFI ---
#define WIFI_SSID "FAMILIA SANCHEZ "
#define WIFI_PASSWORD "voluntad"
#define WIFI_CHANNEL 6

// --- CONFIGURACIÓN DE PINES ---
const int RELAY_PIN = 26;          // Pin para controlar el relé de la bomba de agua
const int MOISTURE_SENSOR_PIN = 34; // Pin ANALÓGICO para el sensor de humedad (ADC1_CH6)

// --- CONFIGURACIÓN DEL SENSOR ---
// ¡IMPORTANTE! Calibra estos valores según tu sensor y tu tierra.
// Un valor más bajo de analogRead significa MÁS humedad.
const int MOISTURE_WET_VALUE = 1500;  // Valor de A/D cuando la tierra está empapada
const int MOISTURE_DRY_VALUE = 3300;  // Valor de A/D cuando la tierra está seca

// --- VARIABLES GLOBALES ---
WebServer server(80);
bool relayState = false;
int moistureValue = 0;
String moistureStatusText = "Desconocido";
String treeColor = "#A1887F"; // Color inicial del árbol (marrón claro)

// --- VARIABLES PARA LA PROGRAMACIÓN DE RIEGO ---
WiFiUDP ntpUDP;
// Cliente NTP para obtener la hora. El offset es en segundos (UTC-5 para Colombia/Perú -> -5 * 3600)
NTPClient timeClient(ntpUDP, "pool.ntp.org", -18000, 60000);

// Horarios de riego (formato HH:MM) y duración
String wateringTime1 = "07:00";
String wateringTime2 = "19:00";
int wateringDurationSeconds = 30; // Duración del riego en segundos

// Variables para evitar riegos múltiples en el mismo minuto
bool hasWateredToday1 = false;
bool hasWateredToday2 = false;
int lastCheckedDay = -1;

// --- FUNCIÓN PARA ENVIAR LA PÁGINA WEB (HTML, CSS, SVG) ---
void sendHtml() {
  String response = R"(
    <!DOCTYPE html><html>
      <head>
        <title>Sistema de Riego ESP32</title>
        <meta name="viewport" content="width=device-width, initial-scale=1">
        <style>
          html { font-family: 'Segoe UI', sans-serif; text-align: center; background-color: #f0f0f0; }
          body { max-width: 600px; margin: 0 auto; padding: 20px; }
          h1 { color: #00695C; } 
          .card { background-color: white; padding: 20px; border-radius: 8px; box-shadow: 0 2px 4px rgba(0,0,0,0.1); margin-bottom: 20px; }
          .tree-container { margin: 20px 0; }
          #tree-svg { transition: fill 0.5s ease; }
          .status { font-size: 1.5em; font-weight: bold; margin-bottom: 15px; color: #333; }
          .btn { display: block; background-color: #4CAF50; border: none; color: #fff; padding: 15px 30px;
                 font-size: 1.2em; text-decoration: none; border-radius: 5px; cursor: pointer; transition: background-color 0.3s; }
          .btn.OFF { background-color: #F44336; }
          .form-group { margin-bottom: 15px; text-align: left; }
          .form-group label { display: block; margin-bottom: 5px; color: #555; }
          .form-group input { width: 100%; padding: 8px; box-sizing: border-box; border: 1px solid #ccc; border-radius: 4px; }
          .submit-btn { background-color: #007BFF; color: white; border: none; padding: 10px 15px; border-radius: 5px; font-size: 1em; cursor: pointer; }
        </style>
      </head>
      <body>
        <h1>Riego Autom&aacutetico Inteligente</h1>

        <div class="card">
          <h2>Estado de Humedad</h2>
          <div class="tree-container">
            <svg id="tree-svg" width="100" height="120" viewBox="0 0 120 140">
              <rect x="45" y="90" width="30" height="50" fill="#795548"/>
              <circle cx="60" cy="60" r="50" fill="TREE_COLOR"/>
              <circle cx="30" cy="70" r="30" fill="TREE_COLOR"/>
              <circle cx="90" cy="70" r="30" fill="TREE_COLOR"/>
            </svg>
          </div>
          <p class="status">MOISTURE_STATUS_TEXT</p>
        </div>

        <div class="card">
          <h2>Control Manual</h2>
          <p>Activa o desactiva la bomba de agua manualmente.</p>
          <a href="/manualToggle" class="btn RELAY_BUTTON_CLASS">RELAY_BUTTON_TEXT</a>
        </div>

        <div class="card">
          <h2>Programar Riego Diario</h2>
          <form action="/setSchedule" method="POST">
            <div class="form-group">
              <label for="time1">Primera hora de riego:</label>
              <input type="time" id="time1" name="time1" value="TIME1_VALUE">
            </div>
            <div class="form-group">
              <label for="time2">Segunda hora de riego:</label>
              <input type="time" id="time2" name="time2" value="TIME2_VALUE">
            </div>
            <div class="form-group">
              <label for="duration">Duraci&oacuten del riego (segundos):</label>
              <input type="number" id="duration" name="duration" min="1" value="DURATION_VALUE">
            </div>
            <button type="submit" class="submit-btn">Guardar Programaci&oacuten</button>
          </form>
        </div>
      </body>
    </html>
  )";

  // Reemplazar placeholders con valores actuales
  response.replace("TREE_COLOR", treeColor);
  response.replace("MOISTURE_STATUS_TEXT", moistureStatusText);
  if (relayState) {
    response.replace("RELAY_BUTTON_TEXT", "Apagar Riego Manualmente");
    response.replace("RELAY_BUTTON_CLASS", "OFF");
  } else {
    response.replace("RELAY_BUTTON_TEXT", "Encender Riego Manualmente");
    response.replace("RELAY_BUTTON_CLASS", "");
  }
  response.replace("TIME1_VALUE", wateringTime1);
  response.replace("TIME2_VALUE", wateringTime2);
  response.replace("DURATION_VALUE", String(wateringDurationSeconds));
  
  server.send(200, "text/html", response);
}

// --- FUNCIÓN PARA LEER EL SENSOR DE HUMEDAD ---
void checkMoisture() {
  moistureValue = analogRead(MOISTURE_SENSOR_PIN);
  
  // Mapear el valor del sensor a un estado y color
  // Recuerda: valor bajo = húmedo, valor alto = seco
  if (moistureValue < MOISTURE_WET_VALUE) {
    moistureStatusText = "Tierra H&uacutemeda";
    treeColor = "#2E7D32"; // Verde oscuro
  } else if (moistureValue >= MOISTURE_WET_VALUE && moistureValue < MOISTURE_DRY_VALUE) {
    moistureStatusText = "Humedad Normal";
    treeColor = "#66BB6A"; // Verde claro
  } else {
    moistureStatusText = "Tierra Seca";
    treeColor = "#A1887F"; // Marrón
  }
}

// --- FUNCIÓN PARA CONTROLAR EL RELÉ ---
void setRelay(bool state) {
  relayState = state;
  digitalWrite(RELAY_PIN, relayState ? HIGH : LOW); // La lógica puede ser invertida según tu relé (HIGH o LOW para activar)
}

// --- MANEJADORES DE RUTAS DEL SERVIDOR WEB ---
void handleManualToggle() {
  setRelay(!relayState);
  sendHtml();
}

void handleSetSchedule() {
  if (server.hasArg("time1") && server.hasArg("time2") && server.hasArg("duration")) {
    wateringTime1 = server.arg("time1");
    wateringTime2 = server.arg("time2");
    wateringDurationSeconds = server.arg("duration").toInt();
    
    Serial.println("Nueva programación guardada:");
    Serial.println("Hora 1: " + wateringTime1);
    Serial.println("Hora 2: " + wateringTime2);
    Serial.println("Duración: " + String(wateringDurationSeconds) + "s");
  }
  // Redirigir al usuario a la página principal
  server.sendHeader("Location", "/");
  server.send(303);
}

// --- LÓGICA DE RIEGO AUTOMÁTICO ---
void handleAutomaticWatering() {
  if (!timeClient.update()) {
    return; // No se pudo actualizar la hora, salir
  }

  int currentDay = timeClient.getDay();
  if (currentDay != lastCheckedDay) {
    hasWateredToday1 = false;
    hasWateredToday2 = false;
    lastCheckedDay = currentDay;
    Serial.println("Es un nuevo día. Reseteando banderas de riego.");
  }

  String currentTime = timeClient.getFormattedTime().substring(0, 5);

  // Comprobar primer horario
  if (currentTime == wateringTime1 && !hasWateredToday1 && !relayState) {
    Serial.println("¡Hora de riego 1! Encendiendo bomba.");
    setRelay(true);
    hasWateredToday1 = true;
    delay(wateringDurationSeconds * 1000); // Esperar la duración del riego
    setRelay(false);
    Serial.println("Riego 1 finalizado.");
  }

  // Comprobar segundo horario
  if (currentTime == wateringTime2 && !hasWateredToday2 && !relayState) {
    Serial.println("¡Hora de riego 2! Encendiendo bomba.");
    setRelay(true);
    hasWateredToday2 = true;
    delay(wateringDurationSeconds * 1000); // Esperar la duración del riego
    setRelay(false);
    Serial.println("Riego 2 finalizado.");
  }
}


// --- FUNCIÓN DE CONFIGURACIÓN INICIAL (SETUP) ---
void setup(void) {
  Serial.begin(115200);
  pinMode(RELAY_PIN, OUTPUT);
  setRelay(false); // Asegurarse que el relé esté apagado al iniciar

  // Conexión WiFi
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD, WIFI_CHANNEL);
  Serial.print("Conectando a WiFi " + String(WIFI_SSID));
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println(" ¡Conectado!");
  Serial.print("Dirección IP: ");
  Serial.println(WiFi.localIP());

  // Iniciar cliente NTP para obtener la hora
  timeClient.begin();

  // Definir las rutas del servidor web
  server.on("/", HTTP_GET, sendHtml);
  server.on("/manualToggle", HTTP_GET, handleManualToggle);
  server.on("/setSchedule", HTTP_POST, handleSetSchedule);

  // Iniciar servidor
  server.begin();
  Serial.println("Servidor HTTP iniciado");
}

// --- BUCLE PRINCIPAL (LOOP) ---
void loop(void) {
  server.handleClient(); // Atender peticiones del cliente web
  
  // Estas tareas se ejecutan repetidamente
  checkMoisture();            // Leer el sensor de humedad
  handleAutomaticWatering();  // Comprobar si es hora de regar
  
  // Pequeña pausa para no saturar el procesador
  delay(10); 
}