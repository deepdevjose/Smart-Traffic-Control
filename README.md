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

Conecta un teléfono o computadora a **Smart-Traffic-Lab** con la contraseña **TrafficLab214** y abre [http://192.168.4.1/](http://192.168.4.1/). Mantén la conexión si el dispositivo avisa que la red carece de internet. El estado en JSON está en `GET /api/status`. **Cámara en vivo** reproduce el flujo [MJPEG de la ESP32](http://192.168.4.1:81/stream) y conserva las estadísticas. La transmisión admite un visor simultáneo. Usa **Pausar video** para liberar la conexión.

## Versión estable para CW2

La etiqueta Git `v0.2-vision-baseline` identifica el firmware normal con el control adaptativo y la recuperación UVC. El [microbenchmark JPEG](tests/jpeg_decoder/README.md) es un proyecto de banco independiente.

## Línea base de visión

`camera_task` gestiona la adquisición UVC. La publicación JPEG guarda el último fotograma en PSRAM y señala su disponibilidad. `vision_task` copia ese fotograma a un búfer propio, lo decodifica a escala 1:4, recorta una región inferior central y genera una entrada de luminancia de 96 × 96 con relleno para conservar la relación de aspecto. La notificación conserva una sola señal pendiente y permite saltar directamente al fotograma más reciente. `traffic_task` ejecuta la máquina de estados con sus entradas físicas y simuladas.

`GET /api/vision` expone memoria libre y mayor bloque disponible de RAM interna/PSRAM, tiempos de copia JPEG, decodificación, preparación del ROI y pipeline completo, con acumulados en microsegundos, errores, fotogramas procesados y enviados por MJPEG. El campo `inference_us` queda en `null` hasta integrar un modelo.

Conéctate a la red de la placa y pausa el video del panel para liberar el visor. La prueba mantiene abierta una sola transmisión y compara su tasa con visión pausada y activa. Al terminar restaura el estado inicial.

```sh
python tests/vision_benchmark.py --seconds 60 --repeats 3
```

En la línea base anterior a retirar la espera fija, con dos ventanas de 8 s y video de 480 × 320, el stream entregó 6,11 FPS con el preprocesamiento pausado y 4,85 FPS con el preprocesamiento activo. Se prepararon 19 fotogramas con una media de 180 ms por fotograma y cero errores de decodificación. Durante la ventana activa había 190 035 bytes libres de RAM interna y 3 787 320 bytes libres de PSRAM. Los búferes se mantienen reservados al pausar para poder reanudar con la misma asignación de memoria.

En el [benchmark optimizado](tests/results/vision_benchmark_60s.json), tres pares de ventanas de 60 s, la visión procesó 792 fotogramas, saltó 265 y registró cero errores de decodificación. El pipeline promedió 162,8 ms por fotograma exitoso. La copia JPEG promedió 1,4 ms, la decodificación 159,1 ms y el ROI 2,3 ms.

La recuperación UVC cierra el stream ante un error de transferencia, 5 s sin el primer JPEG o 3 s de silencio tras recibir imágenes. Si la cámara sigue enumerada, vuelve a abrirla con reintentos espaciados. Si se desconecta, espera la siguiente enumeración.

Los resultados de pérdida de fotogramas y reconexión física están en el [registro de pruebas UVC](tests/results/uvc_recovery.md). La [sección de evaluación para el CW2](docs/cw2-vision-evaluation.md) reúne el método, los resultados y el siguiente experimento de decodificación.

Para ensayar el watchdog con la cámara conectada, compila temporalmente con `idf.py -D SMART_TRAFFIC_TEST_UVC_STALL=ON build`. Ese firmware descarta los fotogramas durante 4,5 s una vez por arranque. Comprueba el timeout y que el contador vuelva a avanzar. Compila después con `-D SMART_TRAFFIC_TEST_UVC_STALL=OFF` para restaurar el firmware normal.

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
