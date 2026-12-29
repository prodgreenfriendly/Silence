# Silence

Grabador y editor de audio VST3 (Windows 64 bits) para usar en FL Studio.

## Instalación
1. Descarga `Silence-Windows-VST3.zip` desde Releases.
2. Copia la carpeta `Silence.vst3` en `C:\Program Files\Common Files\VST3`.
3. En FL Studio: Options > Manage plugins > Find installed plugins.
4. Carga Silence como efecto en un canal del Mixer.

## Uso
- **Grabar:** al pulsar, al entrar señal (umbral) o al dar Play en FL.
- **Quitar ruido:** pulsa *Quitar ruido*. Para afinar, selecciona antes un trozo que sea solo ruido y pulsa *Aprender de la selección*, quita la selección y vuelve a limpiar.
- **Quitar picos:** ajusta el techo y pulsa *Quitar picos*.
- **Más herramientas** muestra la edición avanzada y **Vista 3D** el paisaje de frecuencias.
- **Exportar:** *Arrastrar a FL* lleva la selección (o todo) a la Playlist o al Channel Rack.
- **Atajos:** Espacio, R, M, Supr, Ctrl+Z/Y/X/C/V/A. Si FL captura las teclas, usa los botones.
- Rueda: zoom. Mayús+rueda: desplazar. Doble clic: seleccionar entre marcas. Clic derecho: marca.

El audio se guarda dentro del proyecto de FL (las tomas grandes, en `Documentos\Silence\Proyectos`).

## Compilar
`cmake -B build -A x64` y `cmake --build build --config Release --target Silence_VST3`

Usa JUCE 8 (licencia AGPLv3 o comercial; revísala antes de distribuir el plugin).
