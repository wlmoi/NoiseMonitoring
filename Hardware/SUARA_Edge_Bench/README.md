# SUARA Edge Bench · FreeCAD

Model lengkap untuk meninjau layout kamera OV5640, ESP32-S3, GPS, mikrofon luar, jalur USB/daya, baki, cover dan perisai. Model berasal dari assembly STEP nominal pada `SUARA_Master_Hardware_Reference.zip` V11. Referensi mic holder STL dari `Hardware/Desain_02_Ver_06` ada dalam grup pembanding model. Semua dimensi CAD dalam mm. Papan dan modul komersial masih berupa envelope nominal.

## Buka dan telusuri model

1. Buka `SUARA_Edge_Bench_Assembly.FCStd` di FreeCAD. Gunakan grup **01 | Assembly nominal** untuk melihat komponen asli dan menukar visibilitas cover. Enclosure nominal berukuran 200×180×90 mm.
2. Grup **02 | Editable interface trials** berisi `Camera clearance and PCB envelope (mm)` dan `M05 | Camera PCB relief`. Ubah `SideClearance` atau `FloorClearance`, lalu jalankan **Recompute**. Posisi volume relief terikat ke envelope E03. Hasil M14 yang ditampilkan adalah bagian yang tersisa di atas tray. Riwayat boolean cut disimpan sebagai objek terpisah karena hasil awalnya terpecah dua solid.
3. Grup **03 | Provenance and assembly holds** memuat koneksi FFC, I2S dan GPS. Lihat `GPIO.md` untuk wiring lengkap, lalu cocokkan ulang dimensi PCB, lens offset, konektor FFC, standoff, celah USB dan radius kabel sebelum membuat fisiknya.
4. Grup **04 | Reference only** memuat mic holder B200 untuk dibandingkan. Bentuk dan posisi mic holder historis bukan posisi pemasangan dalam model Edge Bench.

## Pemeriksaan geometri

| Pasangan | Volume irisan awal | Setelah revisi |
| --- | ---: | ---: |
| M05 carrier kamera dan envelope PCB E03 | 126,3611 mm³ | 0,0000 mm³ |
| M14 rak GPS dan tray M04 | 408,2827 mm³ | 0,0000 mm³ |

Kedua part hasil revisi adalah satu solid valid. Cek dihitung dengan operasi `common()` OpenCASCADE dalam FreeCAD, kemudian file FCStd dibuka ulang untuk memastikan kedua solid masih valid. Angka berlaku untuk geometri nominal yang diperiksa.

Masing-masing rel kamera H06 masih punya irisan sekitar 119,86 mm³ dengan tray M04. Rute daya H17-P1 dan kabel mikrofon H13 masih beririsan dengan organizer M09. Ukur radius tekuk dan ruang saat cover menutup sebelum menentukan rute baru. Pemeriksaan fisik juga perlu mencakup penguncian rak GPS, akses FFC, pemasangan lensa dan fastener, ventilasi, serta respons akustik housing mikrofon. Model ini untuk uji fit dan perencanaan bench. Rilis cetak atau instalasi luar ruang menunggu pengukuran unit fisik dan pengujian beban/lingkungan.

`cad-audit.json` memuat hash STEP dan hasil cek. `build_suara_freecad.FCMacro` mereproduksi model menggunakan path STEP di `SUARA_CAD_STEP`, path STL pembanding `Mic_holder.stl` di `SUARA_CAD_LEGACY_MIC`, dan direktori output di `SUARA_CAD_OUTPUT`.
