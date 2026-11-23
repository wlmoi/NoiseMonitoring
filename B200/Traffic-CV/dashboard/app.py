"""B200 consolidated Streamlit dashboard for traffic detection and review."""

from collections import Counter
import csv
from io import BytesIO
import json
import logging
import os
from pathlib import Path
from threading import Lock

import streamlit as st

ROOT = Path(__file__).resolve().parent
DATA = ROOT / 'data'
logger = logging.getLogger(__name__)


class PhotoInputError(ValueError):
    """The supplied image cannot be opened or is too large."""


st.set_page_config(page_title='B200 Traffic Monitoring', page_icon='🚦', layout='wide')
st.title('B200 Traffic Monitoring', anchor=False)
st.markdown('**Dikembangkan oleh [William Anthony](https://wlmoi.vercel.app/)**')
st.caption('Verifikasi rekaman jalan, deteksi kendaraan pada foto, dan analisis suara dari video.')
section = st.radio('Halaman', ['Replay & verifikasi', 'Data deteksi', 'Uji foto', 'Sumber suara', 'Kamera & arsitektur'],
                   horizontal=True, label_visibility='collapsed')


@st.cache_data
def report():
    summary = json.loads((DATA / 'summary.json').read_text(encoding='utf-8'))
    with (DATA / 'frames.csv').open(encoding='utf-8', newline='') as handle:
        frames = list(csv.DictReader(handle))
    with (DATA / 'tracks.csv').open(encoding='utf-8', newline='') as handle:
        tracks = list(csv.DictReader(handle))
    return summary, frames, tracks


@st.cache_resource
def photo_model():
    os.environ.setdefault('YOLO_AUTOINSTALL', 'false')
    os.environ.setdefault('YOLO_CONFIG_DIR', str(ROOT.parent / '.ultralytics'))
    import torch
    from ultralytics import YOLO

    torch.set_num_threads(2)
    return YOLO(str(ROOT.parent / 'models' / 'yolo11n.pt')), Lock()


def detect_photo(raw):
    from PIL import Image, ImageOps, UnidentifiedImageError

    try:
        with Image.open(BytesIO(raw)) as source:
            if source.width * source.height > 16_000_000:
                raise PhotoInputError('Ukuran gambar melebihi 16 megapiksel.')
            image = ImageOps.exif_transpose(source).convert('RGB')
    except Image.DecompressionBombError as error:
        raise PhotoInputError('Ukuran gambar melebihi 16 megapiksel.') from error
    except (UnidentifiedImageError, OSError) as error:
        raise PhotoInputError('Foto tidak dapat dibaca. Coba ekspor ulang sebagai JPG, PNG, atau WebP.') from error
    image.thumbnail((1600, 1600))
    model, lock = photo_model()
    with lock:
        result = model.predict(image, imgsz=416, conf=0.35, classes=[2, 3, 5, 7],
                               device='cpu', verbose=False)[0]
    counts = Counter(result.names[int(cls)] for cls in result.boxes.cls)
    return result.plot()[:, :, ::-1].copy(), dict(counts)


summary, frames, tracks = report()

if section == 'Replay & verifikasi':
    st.header('Rekaman jalan 00:00–03:00', anchor=False)
    cards = st.columns(4)
    cards[0].metric('Frame dianalisis', f'{summary["analyzed_frames"]:,}')
    cards[1].metric('Frame dengan kendaraan terlacak', f'{summary["frames_with_any_vehicle_track"]:,}')
    cards[2].metric('ID pelacakan berbeda', sum(summary['distinct_tracker_ids_by_last_voted_class'].values()))
    cards[3].metric('Median deteksi + pelacakan', f'{summary["median_detection_tracking_ms"]:.1f} ms')
    point = st.selectbox('Mulai tayangan dari', [0, 20, 40, 60, 120],
                         format_func=lambda t: f'{t // 60:02d}:{t % 60:02d}')
    media = os.getenv('B200_REPLAY_VIDEO', str(DATA / 'annotated.mp4'))
    if media.startswith('https://') or Path(media).is_file():
        st.video(media, start_time=point)
        st.caption('Kotak dan ID berasal dari hasil pengujian asli pada 8 fps. Putar atau geser video untuk mengecek objek.')
    else:
        st.info('Video beranotasi belum dipasang pada server ini. Data deteksi tetap tersedia.')
    st.link_button('Buka sumber YouTube', summary['source_reference'])
    st.caption('Trek audio rekaman tersedia di halaman Sumber suara.')
    st.markdown('**Cek menit 01:00.** Dua motor yang sedang bergerak terlihat dengan kotak deteksi. '
                'Skuter ungu yang parkir juga memiliki ID. Beberapa objek jauh atau tumpang tindih tidak mendapat kotak.')
    st.caption('ID model bukan hitungan kendaraan jalan yang telah diverifikasi dan bukan ukuran akurasi.')

elif section == 'Data deteksi':
    st.header('Periksa keluaran per frame', anchor=False)
    second = st.slider('Detik video', 0, 179, 60)
    frame = min(frames, key=lambda row: abs(float(row['time_s']) - second))
    rows = [row for row in tracks if row['source_frame'] == frame['source_frame']]
    st.write(f'Frame {frame["source_frame"]} pada {float(frame["time_s"]):.3f} detik ({len(rows)} track)')
    st.dataframe(rows, hide_index=True)
    st.subheader('ID berdasarkan kelas terakhir', anchor=False)
    st.bar_chart([{'kelas': label, 'jumlah': count}
                  for label, count in summary['distinct_tracker_ids_by_last_voted_class'].items()],
                 x='kelas', y='jumlah')
    for filename, label in [('summary.json', 'Unduh ringkasan JSON'), ('tracks.csv', 'Unduh seluruh track CSV'),
                            ('frames.csv', 'Unduh daftar frame CSV')]:
        st.download_button(label, (DATA / filename).read_bytes(), filename)

elif section == 'Uji foto':
    st.header('Deteksi foto baru', anchor=False)
    mode = st.radio('Sumber gambar', ['Unggah foto', 'Kamera browser'], horizontal=True)
    photo = (st.file_uploader('JPG, PNG, atau WebP', type=['jpg', 'jpeg', 'png', 'webp'], max_upload_size=8)
             if mode == 'Unggah foto' else st.camera_input('Ambil gambar kamera'))
    if photo and st.button('Jalankan YOLO11n', type='primary'):
        try:
            if photo.size > 8 * 1024 * 1024:
                raise PhotoInputError('Batas file adalah 8 MB.')
            with st.spinner('Mendeteksi kendaraan…'):
                annotated, counts = detect_photo(photo.getvalue())
            st.image(annotated, width='stretch')
            st.write(counts or 'Tidak ada kendaraan yang melewati ambang deteksi.')
        except PhotoInputError as error:
            st.error(str(error))
        except ImportError:
            logger.exception('Photo detection dependency could not be loaded')
            st.error('Dependensi deteksi tidak bisa dimuat di server. Detail tersedia di log aplikasi.')
        except Exception:
            logger.exception('Photo inference failed')
            st.error('Model gagal memproses foto. Detail tersedia di log aplikasi.')
    st.caption('Kelas YOLO11n untuk uji foto meliputi motor, mobil, bus, dan truk.')

elif section == 'Sumber suara':
    from sound_events import AudioInputError, classify, decode_audio, load_model, wave_bytes

    st.header('Sumber suara dalam video', anchor=False)
    st.write('Unggah video dengan audio untuk mencari kejadian seperti klakson, mesin, percakapan, atau musik.')
    st.caption('YAMNet menganalisis audio asli dalam jendela sekitar satu detik. Skor menunjukkan kecocokan kelas. '
               'Satu trek audio tidak dapat menentukan arah suara atau memastikan kendaraan mana yang menghasilkannya.')
    mode = st.radio('Sumber rekaman', ['Rekaman jalan 00:00–03:00', 'Unggah video atau audio'], horizontal=True)
    replay_audio = DATA / 'replay-audio.m4a'
    media = None
    if mode == 'Unggah video atau audio':
        media = st.file_uploader('Video atau audio', type=['mp4', 'mov', 'webm', 'mkv', 'wav', 'm4a', 'mp3'],
                                 max_upload_size=80, help='Maksimal 80 MB. Analisis dibatasi pada 3 menit pertama.')
    elif replay_audio.is_file():
        st.audio(str(replay_audio), format='audio/mp4', alt='Audio rekaman jalan')
        st.caption('Tiga menit pertama dari sumber YouTube yang sama dengan replay kendaraan.')
    else:
        st.info('Audio replay belum tersedia di server. Pilih Unggah video atau audio untuk menguji model.')

    audio_model = st.cache_resource(load_model)
    if media or (mode == 'Rekaman jalan 00:00–03:00' and replay_audio.is_file()):
        recording_id = media.file_id if media else 'replay'
        if st.button('Analisis sumber suara', type='primary'):
            st.session_state.pop('sound_report', None)
            try:
                with st.spinner('Membaca audio dan menjalankan YAMNet…'):
                    samples = decode_audio(media.getvalue() if media else replay_audio.read_bytes())
                    interpreter, labels, lock = audio_model(ROOT.parent / 'models' / 'yamnet.tflite')
                    events, peaks = classify(samples, interpreter, labels, lock)
                    audio = wave_bytes(samples) if media else None
                    st.session_state['sound_report'] = (recording_id, audio, events, peaks)
            except AudioInputError as error:
                st.error(str(error))
            except Exception:
                logger.exception('Sound classification failed')
                st.error('Model audio gagal dijalankan di server. Detail tersedia di log aplikasi.')

        sound_report = st.session_state.get('sound_report')
        if sound_report and sound_report[0] == recording_id:
            _, audio, events, peaks = sound_report
            if audio is not None:
                st.audio(audio, format='audio/wav', alt='Audio dari file unggahan')
            if events:
                st.subheader('Kandidat sumber suara', anchor=False)
                st.bar_chart(peaks, x='Kelas AudioSet', y='Skor tertinggi', alt='Skor tertinggi per kelas suara')
                st.subheader('Linimasa suara', anchor=False)
                st.dataframe(events, hide_index=True, alt='Waktu dan skor setiap kandidat sumber suara', column_config={
                    'Mulai (s)': st.column_config.NumberColumn(format='%.2f'),
                    'Akhir (s)': st.column_config.NumberColumn(format='%.2f'),
                    'Skor model': st.column_config.ProgressColumn(min_value=0, max_value=1, format='%.2f'),
                })
            else:
                st.info('Model tidak menemukan kelas suara yang melewati ambang pada bagian yang dianalisis.')

else:
    st.header('Kamera langsung dan alur AI', anchor=False)
    live_url = os.getenv('B200_LIVE_URL', '')
    if live_url.startswith('https://'):
        from streamlit.components.v1 import iframe

        iframe(live_url, height=760, scrolling=True)
    else:
        st.info('Feed perangkat belum dihubungkan ke dashboard ini. Kamu dapat menguji kamera sendiri lewat Uji foto.')
    st.markdown('**USB webcam / kamera Pi → OpenCV → YOLO11n → ByteTrack → kotak, ID, dan hitungan.**')
    st.markdown('YOLO11n membaca piksel dan memprediksi kotak serta kelas. ByteTrack mencocokkan kotak antar-frame '
                'untuk memberi ID. Dasbor live menerima frame terbaru sehingga antrean tidak terus bertambah saat model tertinggal.')
    st.subheader('Cara kerja CNN', anchor=False)
    flow = DATA / 'cnn-data-flow.gif'
    if flow.is_file():
        st.image(str(flow), width='stretch', caption='Lima langkah dari frame jalan sampai kotak dan ID kendaraan.')
        st.caption('Visual tepi adalah ilustrasi konsep filter CNN. Kotak dan ID terakhir berasal dari hasil uji asli pada 01:00.')
        with st.expander('Lihat contoh frame beranotasi pada 01:00'):
            st.image(str(DATA / 'cnn-example.jpg'), width='stretch')
    st.markdown('Convolutional neural network (CNN) menggeser filter yang dipelajari melintasi gambar. '
                'Lapisan awal mengenali pola kecil seperti tepi dan tekstur. Lapisan berikutnya menggabungkan pola itu '
                'menjadi ciri kendaraan. Pada YOLO11n, backbone mengambil ciri visual, neck menggabungkan peta ciri '
                'dari beberapa ukuran, dan detection head memprediksi posisi kotak serta skor kelas. '
                'ByteTrack kemudian mencocokkan kotak antar-frame untuk menjaga ID kendaraan.')
    st.subheader('Dataset dan sumber rekaman', anchor=False)
    st.markdown('**Bobot deteksi:** YOLO11n resmi dari Ultralytics, dilatih sebelumnya pada **MS COCO** untuk '
                '80 kelas umum. Dashboard memakai kelas COCO mobil, motor, bus, dan truk. Pada replay, bus dan truk '
                'digabungkan menjadi `heavy_vehicle`. Model ini belum dilatih ulang untuk membedakan angkot atau van.')
    st.markdown('**Rekaman uji:** tiga menit pertama video lalu lintas Indonesia karya **ZESN4 Ambience**, '
                'ditinjau pada 8 frame per detik. Rekaman ini digunakan untuk pengujian kualitatif dan tidak masuk pelatihan. '
                'Klip belum memiliki anotasi ground truth untuk menghitung akurasi.')
    st.subheader('Referensi', anchor=False)
    st.markdown('[Ultralytics YOLO11](https://docs.ultralytics.com/models/yolo11) · '
                '[Lin et al., Microsoft COCO (2014)](https://arxiv.org/abs/1405.0312) · '
                '[Zhang et al., ByteTrack (ECCV 2022)](https://www.ecva.net/papers/eccv_2022/papers_ECCV/html/315_ECCV_2022_paper.php) · '
                '[Rekaman ZESN4 Ambience](https://www.youtube.com/watch?v=esF3NYmIg5g)')
    st.markdown('Untuk kamera laptop atau Raspberry Pi, jalankan `Start-Live.ps1` di laptop. '
                'Untuk Pi, buka terowongan pribadi lewat `Connect-Pi3B.ps1` lebih dulu. '
                'Integrasi webcam publik di halaman ini memakai satu snapshot yang kamu ambil sendiri di tab Uji foto.')
    with st.expander('Batas pengukuran'):
        st.markdown('Jumlah ID bukan volume lalu lintas. Hitungan garis membutuhkan konfigurasi lokasi. '
                    'Kecepatan membutuhkan homografi yang dikalibrasi. LAeq berasal dari sistem pengukuran suara terpisah.')
