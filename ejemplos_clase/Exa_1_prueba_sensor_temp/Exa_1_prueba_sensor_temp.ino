#include <Wire.h>
#include <Adafruit_ADS1X15.h>
#include <Adafruit_AHTX0.h>

Adafruit_ADS1115 ads;
Adafruit_AHTX0 aht;

// Constante de sensibilidad promedio de la termocupla Tipo K (~41 uV/°C)
const float SEEBECK_COEFFICIENT = 0.04127; // mV por cada °C

void setup() {
  Serial.begin(115200);
  Wire.begin(8, 9); // Inicializa I2C en los pines estándar del ESP32

  // Inicializar AHT10
  if (!aht.begin()) {
    Serial.println("¡No se pudo encontrar el sensor AHT10!");
    while (1) delay(10);
  }

  // Inicializar ADS1115
  // GAIN_SIXTEEN configura el rango a +/-0.256V (1 bit = 0.0078125 mV)
  ads.setGain(GAIN_SIXTEEN); 
  if (!ads.begin()) {
    Serial.println("¡No se pudo encontrar el módulo ADS1115!");
    while (1) delay(10);
  }

  Serial.println("Sensores listos y configurados.");
}

void loop() {
  sensors_event_t humidity, temp;
  aht.getEvent(&humidity, &temp);
  float t_junta_fria = temp.temperature;

  // 1. Sobremuestreo del ADS1115
  float suma_mv = 0;
  const int num_muestras = 15;

  for(int i = 0; i < num_muestras; i++) {
    int16_t results = ads.readADC_Differential_0_1();
    suma_mv += (ads.computeVolts(results) * 1000.0);
    delay(5);
  }
  
  float v_medido_mv = suma_mv / num_muestras;

  // 2. Compensación de Junta Fría (Conversión Temp a mV para Tipo K, rango 0-50 °C)
  // Coeficientes directos aproximados para ambiente: c1 = 0.03945, c2 = 0.0000236
  float v_junta_fria_mv = (0.03945 * t_junta_fria) + (0.0000236 * (t_junta_fria * t_junta_fria));
  
  float v_total_mv = v_medido_mv + v_junta_fria_mv;

  // 3. Cálculo de temperatura final usando el polinomio NIST
  float t_objeto = calcularTempNIST(v_total_mv);

  Serial.print("Temp. Placa: ");
  Serial.print(t_junta_fria, 2);
  Serial.print(" °C | Voltaje Total: ");
  Serial.print(v_total_mv, 4);
  Serial.print(" mV | Temp. NIST: ");
  Serial.print(t_objeto, 1);
  Serial.println(" °C");

  delay(100); 
}

// Coeficientes NIST ITS-90 inversos para termocupla Tipo K (Rango 0 °C a 500 °C)
// Validos para voltajes de 0 mV a 20.644 mV
float calcularTempNIST(float milivoltios) {
  // Si el voltaje es negativo, requeriría otro set de coeficientes (rango bajo cero)
  if (milivoltios < 0.0) return 0.0; 

  const float d[10] = {
    0.0,
    25.08355,
    0.07860106,
    -0.2503131,
    0.08315270,
    -0.01228034,
    0.0009804036,
    -0.00004413030,
    0.000001057734,
    -0.00000001052755
  };

  // Resolución del polinomio usando el Método de Horner para mayor eficiencia
  float temperatura = d[9];
  for (int i = 8; i >= 0; i--) {
    temperatura = temperatura * milivoltios + d[i];
  }

  return temperatura;
}
/*
void loop() {
  sensors_event_t humidity, temp;
  aht.getEvent(&humidity, &temp);
  float t_junta_fria = temp.temperature;

  // 1. Sobremuestreo para estabilizar las fluctuaciones de la imagen
  float suma_mv = 0;
  const int num_muestras = 15;

  for(int i = 0; i < num_muestras; i++) {
    int16_t results = ads.readADC_Differential_0_1();
    suma_mv += (ads.computeVolts(results) * 1000.0);
    delay(5); // Pequeña pausa entre lecturas del ADC
  }
  
  float v_medido_mv = suma_mv / num_muestras;

  // 2. Compensación de Junta Fría
  float v_junta_fria_mv = t_junta_fria * SEEBECK_COEFFICIENT;
  float v_total_mv = v_medido_mv + v_junta_fria_mv;

  // 3. Cálculo de temperatura
  float t_objeto = v_total_mv / SEEBECK_COEFFICIENT;

  Serial.print("Temp. Placa (Junta Fría): ");
  Serial.print(t_junta_fria, 2);
  Serial.print(" °C | Voltaje Promedio Medido: ");
  Serial.print(v_medido_mv, 4);
  Serial.print(" mV | Temp. Corregida Final: ");
  Serial.print(t_objeto, 1);
  Serial.println(" °C");

  delay(100); 
}*/
/*
void loop() {
  // 1. Leer la temperatura de la Junta Fría (Ambiente) con el AHT10
  sensors_event_t humidity, temp;
  aht.getEvent(&humidity, &temp);
  float t_junta_fria = temp.temperature;

  // 2. Leer la diferencia de voltaje en la termocupla (Modo Diferencial A0 - A1)
  int16_t results = ads.readADC_Differential_0_1();
  
  // Convertir la lectura cruda a milivoltios reales (PGA de 16x de ganancia)
  float v_medido_mv = ads.computeVolts(results) * 1000.0;

  // 3. Compensación de Junta Fría
  // Calculamos cuántos mV teóricos generaría la termocupla a la temperatura ambiente actual
  float v_junta_fria_mv = t_junta_fria * SEEBECK_COEFFICIENT;

  // Sumamos los voltajes para corregir el desfase térmico
  float v_total_mv = v_medido_mv + v_junta_fria_mv;

  // 4. Calcular la temperatura real final del objeto/horno
  float t_objeto = v_total_mv / SEEBECK_COEFFICIENT;

  // Mostrar datos en el Monitor Serie
  Serial.print("Temp. Placa (Junta Fría): ");
  Serial.print(t_junta_fria, 2);
  Serial.print(" °C | Voltaje Medido: ");
  Serial.print(v_medido_mv, 4);
  Serial.print(" mV | Temp. Corregida Final: ");
  Serial.print(t_objeto, 1);
  Serial.println(" °C");

  delay(2000); // Frecuencia de muestreo recomendada para el AHT10
}*/
