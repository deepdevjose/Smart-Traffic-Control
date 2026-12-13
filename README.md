# Smart Traffic Control

Firmware para el prototipo IOT214TC CW2. El semáforo físico representa Norte–Sur. La TFT y el panel HTTP muestran también la señal virtual Este–Oeste.

## Operación

- **Modo adaptativo.** Arranca sin pulsar botones. Cada aproximación alterna su turno de verde. Al iniciar su turno, el controlador asigna `min(15, 5 + 2 × llegadas)` segundos de verde y reinicia la demanda acumulada de esa aproximación. Los cambios pasan por 2 s de amarillo y 1 s con ambos sentidos en rojo.
- **Modo fijo.** Mantén Este–Oeste pulsado al reiniciar y suéltalo cuando se actualice la TFT. Cada verde normal dura 10 s. Usa el mismo patrón de llegadas al comparar ambos modos.
- **Modo diagnóstico.** Mantén Norte–Sur y Este–Oeste pulsados al reiniciar. Cada periférico conserva su archivo de prueba y el panel vuelve a ofrecer pruebas de salida.

El HC-SR04 mide las llegadas físicas Norte–Sur. Los botones Norte–Sur y Este–Oeste agregan demanda simulada a su sentido. La TFT muestra el volumen físico como `VEH` y las llegadas simuladas Este–Oeste como `SIM`.

El botón de emergencia solicita prioridad Norte–Sur y activa el buzzer. Si Este–Oeste está en verde, la señal pasa a amarillo y ambos sentidos quedan en rojo antes de conceder el verde prioritario. Si Norte–Sur ya está en verde, conserva al menos 10 s desde la solicitud. El modo fijo también responde a emergencias. El panel ofrece el retardo hasta el verde prioritario y el máximo retraso de transición programada en `GET /api/status`.

## Simular el controlador

```sh
cc -std=c11 -Wall -Wextra -Werror -Imain main/traffic.c tests/traffic_scenarios.c -o /tmp/smart-traffic-scenarios
/tmp/smart-traffic-scenarios
```

Los escenarios cubren baja y alta demanda, modo fijo y solicitudes de emergencia durante distintas fases. La simulación ejecuta la misma máquina de estados que usa la ESP32.

## Cargar el firmware

Usa ESP-IDF 6.1 o posterior con el entorno activo. Se probó la compilación con ESP-IDF 6.1.1.

```sh
idf.py build
idf.py -p /dev/ttyUSB0 flash monitor
```

El monitor funciona a 115200 bps. Envía `?` para recibir una instantánea JSON. En modo diagnóstico, `l`, `b` y `t` prueban el semáforo, el buzzer y la TFT.

## Abrir el panel

Conecta un teléfono o computadora a **Smart-Traffic-Lab** con la contraseña **TrafficLab214** y abre [http://192.168.4.1/](http://192.168.4.1/). Mantén la conexión si el dispositivo avisa que la red carece de internet. El estado en JSON está en `GET /api/status`.

## Pruebas de banco

| Archivo | Conexiones | Comprobación |
| --- | --- | --- |
| [test_ultrasonic.c](main/test_ultrasonic.c) | TRIG 4, ECHO 5 | Coloca un objeto a 5–15 cm. Verifica la distancia y que el contador suba una vez por aproximación. Retira el objeto más allá de 25 cm y repite. |
| [test_buttons.c](main/test_buttons.c) | Emergencia 6, N–S 7, E–O 13 | Pulsa y suelta un botón a la vez. Su contador debe subir una vez y los demás deben conservar su valor. |
| [test_lamps.c](main/test_lamps.c) | Rojo 15, amarillo 16, verde 17 | Pulsa **Probar semáforo**. Observa los tres colores en orden, durante un segundo cada uno. |
| [test_buzzer.c](main/test_buzzer.c) | Señal 18 | Pulsa **Emitir pitido** y escucha un pulso de 300 ms. |
| [test_tft.c](main/test_tft.c) | RESET 8, DC 9, CS 10, MOSI 11, SCK 12 | Comprueba el patrón rojo, verde, azul y blanco con borde negro. Se envía al arrancar y con **Enviar patrón**. |
| [test_camera.c](main/test_camera.c) | USB-OTG GPIO 19/20 | Conecta la cámara `349c:3307` al USB-OTG con VBUS de 5 V. Verifica que el contador de fotogramas MJPEG siga aumentando. |

GPIO14 queda reservado. En ECHO, coloca 1 kΩ entre el HC-SR04 y GPIO5, y 2 kΩ entre GPIO5 y GND. La prueba parte de botones activos en bajo, LEDs activos en alto y una TFT con perfil ST7735S de 128 × 128. La pantalla y demás salidas se verifican por observación física.

Si la TFT lleva un pin **BLK**, comprueba su conexión de retroiluminación. En el módulo Elecrow DSI14437O, BLK es una entrada de control activa en alto. Puede quedar a 3.3 V para mantener encendida la retroiluminación. Verifica también VCC a 3.3 V y GND común. [Esquema del DSI14437O](https://www.elecrow.com/download/product/DSI14437O/Schematic_Diagram.pdf)
