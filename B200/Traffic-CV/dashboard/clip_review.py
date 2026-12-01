"""Display the audited, offline 30-second clip runs."""
import json
from collections import Counter

import streamlit as st

from vision import NAMES


@st.cache_data
def reports(folder):
    return (json.loads((folder/'reference.json').read_text(encoding='utf-8')),
            json.loads((folder/'results.json').read_text(encoding='utf-8')))


def scores(counts):
    tp, fp, fn = (counts[key] for key in ('tp','fp','fn'))
    def fraction(a, b):
        return f'{a / b:.3f}' if b else '—'
    return fraction(tp,tp+fp), fraction(tp,tp+fn), fraction(2*tp,2*tp+fp+fn)


@st.cache_data(max_entries=12)
def reference_image(path, second, roi, boxes):
    import cv2
    capture = cv2.VideoCapture(str(path))
    try:
        capture.set(cv2.CAP_PROP_POS_FRAMES, int(second) * 10)
        ok, image = capture.read()
    finally:
        capture.release()
    if not ok:
        return None
    cv2.rectangle(image, tuple(roi[:2]), tuple(roi[2:]), (255, 255, 255), 1)
    for label, x1, y1, x2, y2 in boxes:
        cv2.rectangle(image, (x1,y1), (x2,y2), (35,225,255), 2)
        cv2.putText(image, NAMES[label], (x1,max(16,y1-4)), cv2.FONT_HERSHEY_SIMPLEX,
                    .45, (35,225,255), 1, cv2.LINE_AA)
    return cv2.imencode('.jpg', image)[1].tobytes()


def show_validation(folder):
    refs, report = reports(folder)
    st.header('Uji rekaman 30 detik', anchor=False)
    slug = st.radio('Lokasi rekaman', list(refs), format_func=lambda k: refs[k]['name'], horizontal=True)
    ref, result = refs[slug], report['clips'][slug]
    video, details = st.columns([1.75, 1], gap='large')
    with video:
        st.video(str(folder/f'{slug}-review.mp4'), alt=f'Rekaman {ref["name"]} dengan kotak deteksi dan audio asli')
        st.caption(f'Montevideo · {result["frames"]} frame pada 10 fps · Audio lokasi asli')
    with details.container(border=True):
        st.subheader('Kendaraan dalam video', anchor=False)
        for label, n in sorted(result['observations'].items(), key=lambda pair: -pair[1]):
            st.write(f'**{NAMES[label]}** · {n} observasi')
        st.caption('Satu objek yang muncul dalam beberapa frame menyumbang satu observasi per frame.')
        st.subheader('Suara teratas', anchor=False)
        peaks = result['sound_peaks']
        if peaks:
            for row in peaks[:3]:
                st.write(f'{row["Kelas AudioSet"]} · {row["Skor tertinggi"]:.2f}')
        else:
            st.write('Tidak ada kelas suara yang melewati ambang.')
        st.caption('Skor YAMNet menunjukkan kecocokan bunyi pada rekaman.')
    st.subheader('Evaluasi deteksi kendaraan', anchor=False)
    scope = st.radio('Cakupan skor', ['Ketiga lokasi', 'Lokasi pilihan'], horizontal=True)
    selected = report['clips'].values() if scope == 'Ketiga lokasi' else [result]
    counts = Counter(tp=0, fp=0, fn=0)
    frames = 0
    for clip in selected:
        counts.update(clip['counts'])
        frames += len(clip['reviewed'])
    precision, recall, f1 = scores(counts)
    a,b,c = st.columns(3)
    a.metric('F1 mikro', f1, border=True)
    b.metric('Presisi', precision, border=True)
    c.metric('Recall', recall, border=True)
    st.caption(f'{frames} frame berlabel · {counts["tp"]} deteksi cocok (TP) · {counts["fp"]} deteksi tambahan (FP) · '
               f'{counts["fn"]} objek terlewat (FN). Sampel ini terbatas pada lokasi dan waktu yang diuji.')
    with st.expander('Periksa anotasi dan metode F1'):
        st.write('Anotasi referensi dibuat dengan melihat frame tanpa keluaran model pada detik 5, 15, dan 25. '
                 'Pencocokan dilakukan satu per satu pada kelas yang sama, dari skor tertinggi, pada IoU ≥ 0,50. '
                 'Ambang deteksi 0,35. F1 mikro = 2TP / (2TP + FP + FN).')
        st.caption(f'Area evaluasi {ref["name"]} (x1, y1, x2, y2): {ref["roi"]}. '
                   'Pusat kotak harus berada dalam area tersebut dengan ukuran minimal 32 × 20 piksel pada frame 640 × 360.')
        t = st.selectbox('Detik anotasi', list(ref['frames']))
        preview = reference_image(folder/f'{slug}.mp4', t, ref['roi'], ref['frames'][t])
        if preview:
            st.image(preview, caption='Kuning menandai kotak referensi. Garis putih membatasi area evaluasi.')
        st.dataframe([{'Kelas referensi':NAMES[o[0]], **dict(zip(('x1','y1','x2','y2'),o[1:]))}
                      for o in ref['frames'][t]], hide_index=True)
        st.caption('Hasil frame pilihan · ' + ' · '.join(f'{k.upper()} {v}' for k,v in result['reviewed'][t].items()))
    with st.expander('Linimasa suara dan berkas pengujian'):
        st.dataframe(result['sound_events'], hide_index=True)
        st.download_button('Unduh video asli potongan 30 detik', (folder/f'{slug}.mp4').read_bytes(),
                           f'{slug}.mp4', 'video/mp4')
        st.download_button('Unduh hasil deteksi dan suara', json.dumps(result), f'{slug}.json', 'application/json')
        st.download_button('Unduh anotasi referensi', json.dumps(ref), f'{slug}-reference.json','application/json')
    st.caption('Cuplikan dan foto diadaptasi dari MAVD-traffic oleh Pablo Zinemanas, Pablo Cancela, dan Martín Rocamora. '
               '[Dataset](https://doi.org/10.5281/zenodo.4741232) · [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)')
