#include <Wire.h>
#include <Adafruit_ADS1X15.h>
#include <Adafruit_AHTX0.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

// --- CONFIGURACIÓN DE PINES Y PANTALLA ---
#define I2C_SDA 8
#define I2C_SCL 9
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define TEMP_MIN 0
#define TEMP_MAX 300 // Rango máximo para la gráfica (ajústalo según necesites)

// --- OBJETOS DE HARDWARE ---
Adafruit_ADS1115 ads;
Adafruit_AHTX0 aht;
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);

// --- VARIABLES GLOBALES Y FREERTOS ---
int valoresY[SCREEN_WIDTH];
float shared_temperature = 0.0; // Temperatura compartida entre tareas

SemaphoreHandle_t i2c_mutex;  // Protege el bus I2C de colisiones
SemaphoreHandle_t temp_mutex; // Protege la variable de temperatura

// --- PROTOTIPOS ---
float calcularTempNIST(float milivoltios);

void setup() {
  Serial.begin(115200);
  Wire.begin(I2C_SDA, I2C_SCL);

  // Crear Mutexes
  i2c_mutex = xSemaphoreCreateMutex();
  temp_mutex = xSemaphoreCreateMutex();

  // Inicializar AHT10
  if (!aht.begin()) {
    Serial.println("¡No se encontró AHT10!");
    while (1) delay(10);
  }

  // Inicializar ADS1115
  ads.setGain(GAIN_SIXTEEN);
  if (!ads.begin()) {
    Serial.println("¡No se encontró ADS1115!");
    while (1) delay(10);
  }

  // Inicializar Pantalla OLED
  if(!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    Serial.println(F("Fallo al iniciar SSD1306 OLED"));
    for(;;);
  }

  // Llenar gráfica inicialmente en la parte inferior
  for(int i = 0; i < SCREEN_WIDTH; i++) {
    valoresY[i] = SCREEN_HEIGHT - 1;
  }
  display.clearDisplay();
  display.display();

  Serial.println("Sensores y pantalla listos. Iniciando FreeRTOS...");

  // Crear Tareas (Fijadas a diferentes núcleos para mayor rendimiento)
  xTaskCreatePinnedToCore(TaskSensores, "Sensores", 4096, NULL, 1, NULL, 0);
  xTaskCreatePinnedToCore(TaskDisplay, "Pantalla", 4096, NULL, 1, NULL, 1);
}

void loop() {
  // En FreeRTOS, el loop puede quedar vacío.
  vTaskDelete(NULL); 
}

// ==========================================
// TAREA 1: LECTURA DE SENSORES
// ==========================================
void TaskSensores(void *pvParameters) {
  for (;;) {
    sensors_event_t humidity, temp;
    
    // Leer AHT10 (Uso de I2C)
    xSemaphoreTake(i2c_mutex, portMAX_DELAY);
    aht.getEvent(&humidity, &temp);
    xSemaphoreGive(i2c_mutex);
    
    float t_junta_fria = temp.temperature;
    float suma_mv = 0;
    const int num_muestras = 15;

    // Sobremuestreo ADS1115
    for(int i = 0; i < num_muestras; i++) {
      xSemaphoreTake(i2c_mutex, portMAX_DELAY);
      int16_t results = ads.readADC_Differential_0_1();
      xSemaphoreGive(i2c_mutex);
      
      suma_mv += (ads.computeVolts(results) * 1000.0);
      vTaskDelay(pdMS_TO_TICKS(5)); // Pausa sin bloquear otras tareas
    }
    
    float v_medido_mv = suma_mv / num_muestras;

    // Compensación de Junta Fría (corregido operador de multiplicación)
    float v_junta_fria_mv = (0.03945 * t_junta_fria) + (0.0000236 * (t_junta_fria * t_junta_fria));
    float v_total_mv = v_medido_mv + v_junta_fria_mv;

    // Cálculo final NIST
    float t_objeto = calcularTempNIST(v_total_mv);

    // Guardar temperatura para que la pantalla la lea
    xSemaphoreTake(temp_mutex, portMAX_DELAY);
    shared_temperature = t_objeto;
    xSemaphoreGive(temp_mutex);

    Serial.print("Temp. Placa: "); Serial.print(t_junta_fria, 2);
    Serial.print(" °C | Temp. NIST: "); Serial.print(t_objeto, 1); Serial.println(" °C");

    vTaskDelay(pdMS_TO_TICKS(50)); 
  }
}

// ==========================================
// TAREA 2: ACTUALIZACIÓN DE PANTALLA OLED
// ==========================================
void TaskDisplay(void *pvParameters) {
  for (;;) {
    // Leer variable compartida de manera segura
    xSemaphoreTake(temp_mutex, portMAX_DELAY);
    float temperatura = shared_temperature;
    xSemaphoreGive(temp_mutex);

    // Limitar y mapear la temperatura a la pantalla
    float tempLimitada = constrain(temperatura, TEMP_MIN, TEMP_MAX);
    int y = map(tempLimitada, TEMP_MIN, TEMP_MAX, SCREEN_HEIGHT - 1, 0);

    // Desplazar el arreglo (tiempo t)
    for (int i = 0; i < SCREEN_WIDTH - 1; i++) {
      valoresY[i] = valoresY[i + 1];
    }
    valoresY[SCREEN_WIDTH - 1] = y;

    // Dibujar en la pantalla (Uso de I2C)
    xSemaphoreTake(i2c_mutex, portMAX_DELAY);
    
    display.clearDisplay();
    display.drawFastVLine(0, 0, SCREEN_HEIGHT, SSD1306_WHITE);
    display.drawFastHLine(0, SCREEN_HEIGHT - 1, SCREEN_WIDTH, SSD1306_WHITE);
    display.drawFastHLine(0, 0, 3, SSD1306_WHITE);
    display.drawFastHLine(0, SCREEN_HEIGHT / 2, 3, SSD1306_WHITE);

    // Curva de temperatura
    for (int i = 1; i < SCREEN_WIDTH - 1; i++) {
      display.drawLine(i, valoresY[i], i + 1, valoresY[i + 1], SSD1306_WHITE);
    }

    // Texto de la temperatura
    display.fillRect(0, 0, 50, 12, SSD1306_BLACK); 
    display.setTextSize(1);
    display.setTextColor(SSD1306_WHITE);
    display.setCursor(0, 0);
    display.print(temperatura, 1);
    display.print(" C");

    display.display();
    xSemaphoreGive(i2c_mutex); // Liberar el bus I2C

    vTaskDelay(pdMS_TO_TICKS(50)); // Refresco de pantalla
  }
}

// ==========================================
// FUNCIÓN MATEMÁTICA NIST
// ==========================================
float calcularTempNIST(float milivoltios) {
  if (milivoltios < 0.0) return 0.0; 

  const float d[10] = {
    0.0, 25.08355, 0.07860106, -0.2503131, 0.08315270, 
    -0.01228034, 0.0009804036, -0.00004413030, 0.000001057734, -0.00000001052755
  };

  float temperatura = d[9];
  for (int i = 8; i >= 0; i--) {
    temperatura = temperatura * milivoltios + d[i];
  }

  return temperatura;
}