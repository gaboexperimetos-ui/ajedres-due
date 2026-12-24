#pragma once

// Almacenamiento masivo USB de solo lectura con la web y el lanzador.
void msc_poll();
bool msc_host_seen();
bool msc_host_windows();
// True desde que el host leyio datos de la imagen (la unidad se esta montando)
// y momento en que ocurrio, para no esperar un margen fijo a ciegas.
bool msc_media_read();
unsigned long msc_media_at();
