"""B200 consolidated Streamlit dashboard for traffic detection and review."""

from collections import Counter
import csv
from io import BytesIO
import json
import logging
import os
from pathlib import Path

import streamlit as st

ROOT = Path(__file__).resolve().parent
DATA = ROOT / 'data'
logger = logging.getLogger(__name__)


class PhotoInputError(ValueError):
    """The supplied image cannot be opened or is too large."""


st.set_page_config(page_title='B200 · Pemantauan lalu lintas', page_icon='🚦', layout='wide')
st.html(ROOT / 'dashboard.css')
st.title('Pemantauan lalu lintas', anchor=False)
st.caption('Proyek kebisingan B200 · Analisis kendaraan dan suara jalan')
pages = ['Uji 30 detik', 'Uji foto', 'Replay & verifikasi', 'Data deteksi', 'Sumber suara', 'Kamera & arsitektur']
st.session_state.setdefault('section', pages[0])
section = st.segmented_control('Halaman', pages, required=True, wrap=True,
                               key='section', label_visibility='collapsed')

CLASS_NAMES = {'motorcycle': 'Sepeda motor', 'car': 'Mobil', 'heavy_vehicle': 'Kendaraan berat'}


def clock_label(seconds):
    whole = int(seconds)
    return f'{whole // 60:02d}:{whole % 60:02d}'


def open_section(name):
    st.session_state.section = name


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
    from vision import Detector
    return Detector()


def read_photo(raw):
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
    return image


if section in ('Replay & verifikasi', 'Data deteksi'):
    summary, frames, tracks = report()
    times = [float(frame['time_s']) for frame in frames]
    if 'review_index' not in st.session_state:
        st.session_state.review_index = 0


def select_frame():
    def remember_frame():
        st.session_state.review_index = st.session_state.frame_picker

    if 'frame_picker' not in st.session_state:
        st.session_state.frame_picker = st.session_state.review_index
    return st.select_slider(
        'Pilih waktu rekaman', options=range(len(times)), key='frame_picker',
        format_func=lambda i: f'{clock_label(times[i])}.{frames[i]["time_s"].split(".")[-1]}',
        on_change=remember_frame,
    )

if section == 'Uji 30 detik':
    from clip_review import show_validation
    show_validation(ROOT / 'validation')

elif section == 'Replay & verifikasi':
    st.header('Rekaman jalan', anchor=False)
    video, inspector = st.columns([1.9, 1], gap='large')
    with inspector.container(border=True):
        st.subheader('Periksa satu frame', anchor=False)
        index = select_frame()
        frame = frames[index]
        rows = [row for row in tracks if row['source_frame'] == frame['source_frame']]
        st.metric('Objek terlacak pada frame pilihan', len(rows))
        counts = Counter(row['voted_class'] for row in rows)
        if counts:
            st.write(' · '.join(f'{CLASS_NAMES.get(k, k)} **{v}**' for k, v in counts.most_common()))
        st.caption(f'Frame sumber {frame["source_frame"]} · {frame["detect_track_ms"]} ms pemrosesan')
        st.button('Lihat ID dan skor', on_click=open_section, args=('Data deteksi',), width='stretch')
    with video:
        media = os.getenv('B200_REPLAY_VIDEO', str(DATA / 'annotated.mp4'))
        if media.startswith('https://') or Path(media).is_file():
            st.video(media, start_time=int(times[index]))
            st.caption(f'Putar dari {clock_label(times[index])} · Kotak menunjukkan objek dan ID pelacakan.')
        else:
            st.info('Video beranotasi belum tersedia. Data setiap frame dapat diperiksa di panel waktu.')
        if (DATA / 'replay-audio.m4a').is_file():
            with st.expander('Dengarkan audio rekaman pada detik pilihan'):
                st.audio(str(DATA / 'replay-audio.m4a'), format='audio/mp4',
                         start_time=int(times[index]), alt='Audio jalan pada detik pilihan')
                st.caption('Pemutar audio dan video memiliki kontrol terpisah.')
    st.subheader('Ringkasan rekaman', anchor=False)
    cards = st.columns(4)
    cards[0].metric('Frame dianalisis', f'{len(frames):,}'.replace(',', '.'), border=True)
    cards[1].metric('Frame dengan objek', summary['frames_with_any_vehicle_track'], border=True)
    cards[2].metric('ID berbeda', sum(summary['distinct_tracker_ids_by_last_voted_class'].values()), border=True)
    cards[3].metric('Median proses', f'{summary["median_detection_tracking_ms"]:.1f} ms', border=True)
    st.caption('Satu kendaraan dapat memperoleh beberapa ID ketika pelacakan terputus. '
               'Verifikasi manual diperlukan untuk menghitung volume lalu lintas.')
    st.link_button('Rekaman sumber · ZESN4 Ambience', summary['source_reference'])

elif section == 'Data deteksi':
    st.header('Data deteksi', anchor=False)
    index = select_frame()
    frame = frames[index]
    rows = [row for row in tracks if row['source_frame'] == frame['source_frame']]
    st.subheader(f'Frame {frame["source_frame"]}', anchor=False)
    st.caption(f'{frame["time_s"]} detik · {len(rows)} objek terlacak')
    if rows:
        st.dataframe([{'ID': int(r['track_id']), 'Kelas pelacakan': CLASS_NAMES.get(r['voted_class'], r['voted_class']),
                       'Skor observasi': float(r['latest_observation_score']),
                       'ID kelas observasi': int(r['latest_observation_class_id']),
                       **{k: float(r[k]) for k in ('x1', 'y1', 'x2', 'y2')}} for r in rows],
                     hide_index=True, column_config={
                         'Skor observasi': st.column_config.ProgressColumn(min_value=0, max_value=1, format='%.3f')})
    else:
        st.info('Tidak ada objek terlacak pada frame ini.')
    st.button('Putar dari detik ini', on_click=open_section, args=('Replay & verifikasi',))
    st.subheader('ID berdasarkan kelas terakhir', anchor=False)
    st.bar_chart([{'kelas': CLASS_NAMES.get(label, label), 'jumlah': count}
                  for label, count in summary['distinct_tracker_ids_by_last_voted_class'].items()],
                 x='kelas', y='jumlah')
    with st.expander('Unduh data seluruh rekaman'):
        for filename, label in [('summary.json', 'Ringkasan · JSON'), ('tracks.csv', 'Seluruh track · CSV'),
                                ('frames.csv', 'Daftar frame · CSV')]:
            st.download_button(label, (DATA / filename).read_bytes(), filename,
                               mime='application/json' if filename.endswith('.json') else 'text/csv')

elif section == 'Uji foto':
    import hashlib
    import numpy as np
    from PIL import Image
    from vision import NAMES, annotate

    st.header('Deteksi kendaraan pada foto', anchor=False)
    source, settings = st.columns([1.6, 1], gap='large')
    with source:
        mode = st.radio('Sumber gambar', ['Contoh jalan', 'Unggah foto', 'Kamera browser'], horizontal=True)
        if mode == 'Contoh jalan':
            raw = (ROOT / 'validation' / 'contoh.jpg').read_bytes()
        else:
            photo = (st.file_uploader('Pilih JPG, PNG, atau WebP (maks. 8 MB)', type=['jpg','jpeg','png','webp'],
                                      max_upload_size=8) if mode == 'Unggah foto' else st.camera_input('Ambil foto'))
            raw = photo.getvalue() if photo else None
    with settings:
        confidence = st.slider('Ambang skor deteksi', 0.10, 0.90, 0.35, step=0.05,
                               help='Ambang lebih rendah menampilkan lebih banyak kandidat kendaraan.')
        st.caption('Model YOLO11n · Mobil, sepeda motor, bus, dan truk')
    if raw:
        try:
            if len(raw) > 8 * 1024 * 1024:
                raise PhotoInputError('Batas file adalah 8 MB.')
            image = read_photo(raw)
            identity = (hashlib.sha256(raw).hexdigest(), confidence)
            if st.button('Deteksi kendaraan', type='primary'):
                with st.spinner('Mendeteksi kendaraan…'):
                    frame = np.asarray(image)[:, :, ::-1].copy()
                    objects = photo_model().predict(frame, confidence)
                    annotated = Image.fromarray(annotate(frame, objects)[:, :, ::-1])
                    output = BytesIO()
                    annotated.save(output, format='JPEG', quality=92)
                    st.session_state.photo_result = identity, output.getvalue(), objects
            result = st.session_state.get('photo_result')
            if result and result[0] == identity:
                _, jpeg, objects = result
                visual, details = st.columns([1.6, 1], gap='large')
                visual.image(jpeg, caption='Hasil deteksi pada foto pilihan')
                with details:
                    st.subheader(f'{len(objects)} objek terdeteksi', anchor=False)
                    if objects:
                        st.dataframe([{'Kelas':NAMES[o['class']], 'Skor':round(o['score'],3)} for o in objects],
                                     hide_index=True)
                    else:
                        st.info('Coba turunkan ambang atau pilih foto dengan kendaraan lebih dekat.')
                    st.download_button('Unduh foto beranotasi', jpeg, 'deteksi.jpg', 'image/jpeg')
                    st.download_button('Unduh kotak dan skor', json.dumps({'width':image.width,'height':image.height,
                                       'confidence':confidence,'detections':objects}), 'deteksi.json','application/json')
            else:
                source.image(image, caption='Foto yang akan dianalisis')
        except PhotoInputError as error:
            st.error(str(error))
        except ImportError:
            logger.exception('Photo detection dependency could not be loaded')
            st.error('Dependensi deteksi tidak bisa dimuat di server. Detail tersedia di log aplikasi.')
        except Exception:
            logger.exception('Photo inference failed')
            st.error('Model gagal memproses foto. Detail tersedia di log aplikasi.')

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
    with st.expander('Siapkan kamera otomatis pada Raspberry Pi 3 B'):
        st.write('Pada Raspberry Pi OS Lite 64-bit Bookworm, buka folder B200/Traffic-CV di terminal Pi. '
                 'Pasang kamera USB UVC atau kamera CSI, lalu jalankan perintah berikut.')
        st.code('bash pi/install.sh', language='bash')
        st.write('Layanan mencari kamera saat boot dan menjalankan YOLO11n pada Pi. '
                 'Untuk melihat hasil, jalankan terowongan ini dari laptop dengan akun dan alamat Pi milikmu.')
        st.code('ssh -L 8766:127.0.0.1:8766 akun@raspberrypi.local', language='bash')
        st.caption('Buka http://127.0.0.1:8766 pada laptop selama koneksi SSH aktif.')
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

st.divider()
st.caption('B200 Traffic Monitoring · Dikembangkan oleh [William Anthony](https://wlmoi.vercel.app/)')
