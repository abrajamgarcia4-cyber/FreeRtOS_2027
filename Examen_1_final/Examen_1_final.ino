#include <Wire.h>
#include <Adafruit_ADS1X15.h>
#include <Adafruit_AHTX0.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <PID_v1.h> // Instalar desde el gestor de librerías

// --- CONFIGURACIÓN DE PINES Y PANTALLA ---
#define I2C_SDA 8
#define I2C_SCL 9
#define sw1_PIN 11     // Pin del potenciómetro para el Setpoint
#define sw2_PIN 10
#define PWM_PIN 12     // Pin de salida PWM para el actuador (ej. relé de estado sólido)

#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define TEMP_MIN 0
#define TEMP_MAX 300   // Rango máximo ajustado a 300

// --- OBJETOS DE HARDWARE ---
Adafruit_ADS1115 ads;
Adafruit_AHTX0 aht;
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);

// --- VARIABLES GLOBALES, FREERTOS Y PID ---
int valoresY[SCREEN_WIDTH];

// Variables compartidas entre tareas (protegidas por Mutex)
float shared_temperature = 0.0; 
double shared_setpoint = 0.0;
double shared_pwm_output = 0.0;
double current_setpoint = 0.0;

SemaphoreHandle_t i2c_mutex;  
SemaphoreHandle_t data_mutex; // Protege TODAS las variables compartidas (Temp, Setpoint, PWM)

// Variables requeridas por la librería PID (deben ser double)
double pid_Input, pid_Output, pid_Setpoint;

// Constantes del PID (Debes sintonizar estos valores (Tuning) según tu sistema térmico)
double Kp = 10.0, Ki = 1.0, Kd = 0.5; 
PID myPID(&pid_Input, &pid_Output, &pid_Setpoint, Kp, Ki, Kd, DIRECT);

// Configuración de PWM en ESP32
const int pwmFreq = 5000;
const int pwmResolution = 8; // 8 bits (0-255), compatible con la salida PID por defecto

// --- PROTOTIPOS ---
float calcularTempNIST(float milivoltios);

void setup() {
  Serial.begin(115200);
  Wire.begin(I2C_SDA, I2C_SCL);

  // Configurar pines
  pinMode(sw1_PIN, INPUT_PULLUP);
  pinMode(sw2_PIN, INPUT_PULLUP);
  // Configurar canal PWM (usando la API ledc recomendada para ESP32)
  ledcAttach(PWM_PIN, pwmFreq, pwmResolution);

  // Crear Mutexes
  i2c_mutex = xSemaphoreCreateMutex();
  data_mutex = xSemaphoreCreateMutex();

  // Inicializar Sensores y Pantalla (Protegidos por Mutex desde el inicio por buena práctica)
  xSemaphoreTake(i2c_mutex, portMAX_DELAY);
  
  if (!aht.begin()) {
    Serial.println("¡No se encontró AHT10!");
    while (1) delay(10);
  }

  ads.setGain(GAIN_EIGHT);
  if (!ads.begin()) {
    Serial.println("¡No se encontró ADS1115!");
    while (1) delay(10);
  }

  if(!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    Serial.println(F("Fallo al iniciar SSD1306 OLED"));
    for(;;);
  }
  
  xSemaphoreGive(i2c_mutex);

  // Configurar gráfica
  for(int i = 0; i < SCREEN_WIDTH; i++) {
    valoresY[i] = SCREEN_HEIGHT - 1;
  }
  
  // Configurar y encender el PID
  myPID.SetMode(AUTOMATIC);
  // myPID.SetOutputLimits(0, 255); // Por defecto es 0-255, útil si quieres limitarlo a (0, 100) etc.

  Serial.println("Sistema PID Listo. Iniciando FreeRTOS...");

  // Crear Tareas 
  xTaskCreatePinnedToCore(TaskSensores_y_PID, "SensoresPID", 4096, NULL, 1, NULL, 0);

  xTaskCreatePinnedToCore(TaskStateMachine, "StateMachine", 4096, NULL, 1, NULL, 0);

  xTaskCreatePinnedToCore(TaskDisplay, "Pantalla", 4096, NULL, 1, NULL, 1);
}

void loop() {
  vTaskDelete(NULL); 
}

void TaskStateMachine(void *pvParameters) {
  int estado = 0;
  
  // Valores reales para el horno (ajustados a tu requerimiento inicial)
  double T_pre_cal = 150.0; 
  double T_cal = 220.0;
  
  unsigned long tiempo_inicio = 0; // Para contar los 10 segundos

  // Variables para detectar cuándo se presiona el botón (flancos)
  bool ultimo_sw1 = LOW;
  bool ultimo_sw2 = LOW;

  while(1) {
    // 1. Leer Botones (Asumiendo que al presionar dan HIGH/1)
    bool sw1 = !digitalRead(sw1_PIN); // Inicio
    bool sw2 = !digitalRead(sw2_PIN); // Paro

    // 2. Lógica de Paro de Emergencia (Prioridad Máxima)
    // Se ejecuta sin importar en qué estado esté el horno
    if (sw2 == HIGH && ultimo_sw2 == LOW) {
      estado = 0; // Forzar estado de paro
    }
    ultimo_sw2 = sw2;

    // 3. Lógica de Inicio (Solo permite iniciar si está en reposo)
    if (sw1 == HIGH && ultimo_sw1 == LOW && estado == 0) {
      estado = 1; // Iniciar ciclo
    }
    ultimo_sw1 = sw1;

    // 4. Leer temperatura actual de forma SEGURA con el mutex
    double temp_actual = 0;
    xSemaphoreTake(data_mutex, portMAX_DELAY);
    temp_actual = shared_temperature;
    xSemaphoreGive(data_mutex);

    // 5. Máquina de Estados (NO BLOQUEANTE)
    double nuevo_setpoint = 0.0;

    switch(estado) {
      case 0: // PARO / REPOSO
        nuevo_setpoint = 0.0;
        break;

      case 1: // PRECALENTAMIENTO A 150
        nuevo_setpoint = T_pre_cal;
        if (temp_actual >= T_pre_cal) {
          estado = 2; // Ya llegó a 150, pasar a estabilización
          tiempo_inicio = millis(); // Guardar el "reloj" en este instante
        }
        break;

      case 2: // ESTABILIZACIÓN (10 SEGUNDOS)
        nuevo_setpoint = T_pre_cal;
        // Restar el tiempo actual menos el tiempo guardado para ver si pasaron 10,000 ms
        if ((millis() - tiempo_inicio) >= 10000) {
          estado = 3; // Terminó la espera, pasar al siguiente calentamiento
        }
        break;

      case 3: // CALENTAMIENTO A 220
        nuevo_setpoint = T_cal;
        if (temp_actual >= T_cal) {
          estado = 4; // Ya llegó al pico, apagar y enfriar
        }
        break;

      case 4: // ENFRIAMIENTO (Setpoint 0 hasta llegar a temp segura)
        nuevo_setpoint = 0.0;
        if (temp_actual <= 50.0) { // Cuando baje de 50 grados
          estado = 0; // Termina el ciclo y vuelve a reposo
        }
        break;
    }

    // 6. Escribir el nuevo setpoint de forma segura
    xSemaphoreTake(data_mutex, portMAX_DELAY);
    current_setpoint = nuevo_setpoint;
    xSemaphoreGive(data_mutex);

    // 7. Retardo de la tarea (50 ms). Deja respirar a FreeRTOS y sirve como antirrebote.
    vTaskDelay(pdMS_TO_TICKS(50));
  }
}

// ==========================================
// TAREA 1: SENSORES Y CONTROL PID (Núcleo 0)
// ==========================================
void TaskSensores_y_PID(void *pvParameters) {
  for (;;) {
    // 1. Leer AHT10
    sensors_event_t humidity, temp;
    xSemaphoreTake(i2c_mutex, portMAX_DELAY);
    aht.getEvent(&humidity, &temp);
    xSemaphoreGive(i2c_mutex);
    
    float t_junta_fria = temp.temperature;
    
    // 2. Sobremuestreo ADS1115
    float suma_mv = 0;
    const int num_muestras = 15;
    for(int i = 0; i < num_muestras; i++) {
      xSemaphoreTake(i2c_mutex, portMAX_DELAY);
      int16_t results = ads.readADC_Differential_0_1();
      xSemaphoreGive(i2c_mutex);
      
      suma_mv += (ads.computeVolts(results) * 1000.0);
      vTaskDelay(pdMS_TO_TICKS(5)); 
    }
    float v_medido_mv = suma_mv / num_muestras;

    // 3. Compensación y Cálculo NIST
    float v_junta_fria_mv = (0.03945 * t_junta_fria) + (0.0000236 * (t_junta_fria * t_junta_fria));
    float v_total_mv = v_medido_mv + v_junta_fria_mv;
    float t_objeto = calcularTempNIST(v_total_mv);

    // 5. Ejecutar PID
    pid_Input = t_objeto;
    xSemaphoreTake(data_mutex, portMAX_DELAY);
    pid_Setpoint = current_setpoint;
    xSemaphoreGive(data_mutex);

    myPID.Compute(); // Calcula el nuevo valor de pid_Output (0-255)
    
    // 6. Aplicar PWM al pin 12
    ledcWrite(PWM_PIN, (uint32_t)pid_Output);

    // 7. Actualizar variables compartidas para la pantalla
    xSemaphoreTake(data_mutex, portMAX_DELAY);
    shared_temperature = t_objeto;
    shared_setpoint = current_setpoint;
    shared_pwm_output = pid_Output;
    xSemaphoreGive(data_mutex);

    // Debug Serial
    Serial.print("SP: "); Serial.print(current_setpoint, 1);
    Serial.print(" | Ta: "); Serial.print(t_objeto, 1);
    Serial.print(" | PWM: "); Serial.println(pid_Output);

    vTaskDelay(pdMS_TO_TICKS(50)); 
  }
}

// ==========================================
// TAREA 2: ACTUALIZACIÓN DE PANTALLA (Núcleo 1)
// ==========================================
void TaskDisplay(void *pvParameters) {
  
  // --- NUEVO: Control de tiempo de la gráfica ---
  unsigned long tiempoAnterior = 0;
  
  // Ajusta este valor para cambiar el tiempo total de la gráfica.
  // Ejemplos:
  // 500  = 64 segundos de historia
  // 1000 = 2 minutos de historia
  // 4687 = 10 minutos de historia
  const unsigned long intervaloGrafica = 2343; // Tiempo en milisegundos por cada pixel

  for (;;) {
    // 1. Leer datos protegidos
    xSemaphoreTake(data_mutex, portMAX_DELAY);
    float temperatura = shared_temperature;
    float setpoint = shared_setpoint;
    float pwm_out = shared_pwm_output;
    xSemaphoreGive(data_mutex);

    // 2. Lógica de la gráfica (Avanza SOLO cuando se cumple el intervalo)
    if (millis() - tiempoAnterior >= intervaloGrafica) {
      tiempoAnterior = millis(); // Reiniciar el temporizador
      
      float tempLimitada = constrain(temperatura, TEMP_MIN, TEMP_MAX);
      int y = map(tempLimitada, TEMP_MIN, TEMP_MAX, SCREEN_HEIGHT - 1, 20);

      // Desplazar el arreglo
      for (int i = 0; i < SCREEN_WIDTH - 1; i++) {
        valoresY[i] = valoresY[i + 1];
      }
      valoresY[SCREEN_WIDTH - 1] = y;
    }

    // 3. Dibujar en Pantalla
    xSemaphoreTake(i2c_mutex, portMAX_DELAY);
    
    display.clearDisplay();
    
    // Ejes
    display.drawFastVLine(0, 0, SCREEN_HEIGHT, SSD1306_WHITE);
    display.drawFastHLine(0, SCREEN_HEIGHT - 1, SCREEN_WIDTH, SSD1306_WHITE);

    // Curva
    for (int i = 1; i < SCREEN_WIDTH - 1; i++) {
      display.drawLine(i, valoresY[i], i + 1, valoresY[i + 1], SSD1306_WHITE);
    }

    // Área superior negra para el texto
    display.fillRect(0, 0, 128, 10, SSD1306_BLACK); 
    
    display.setTextSize(1);
    display.setTextColor(SSD1306_WHITE);
    
    // Mostrar Temperatura Real (PV)
    display.setCursor(2, 0);
    display.print("Ta:"); display.print(temperatura, 1); display.print("C");

    // Mostrar Setpoint (SP)
    display.setCursor(64, 0);
    display.print("SP:"); display.print(setpoint, 1); display.print("C");

    // Mostrar Salida PWM (0-255)
    display.setCursor(2, 10);
    display.print("PWM:"); display.print(pwm_out, 0);

    display.display();
    xSemaphoreGive(i2c_mutex);

    // Mantenemos el refresco rápido para que los números de la pantalla 
    // reaccionen al instante cuando mueves el potenciómetro
    vTaskDelay(pdMS_TO_TICKS(100)); 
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