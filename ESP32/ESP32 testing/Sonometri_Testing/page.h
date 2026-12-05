#pragma once
static const char PAGE[] PROGMEM=R"SONO(
<!doctype html><html lang="id"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Sonometri Testing</title><style>
body{font:16px system-ui;margin:auto;max-width:780px;padding:24px;background:#eff6f5;color:#163434} section{background:white;padding:20px;margin:16px 0;border-radius:14px} h1,h2{margin-top:0} label{display:block} .grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(155px,1fr));gap:12px} input,select,button{box-sizing:border-box;width:100%;padding:9px;font:inherit;border:1px solid #aac4c0;border-radius:7px;margin:3px 0} button{background:#13615a;color:white;cursor:pointer} button:disabled{opacity:.5} progress{width:100%} small{display:block} #hasil{font-weight:700}
</style><h1>Sonometri Testing</h1><p>Satu titik uji. Satu sesi 60 detik. Simpan hasil sebelum mulai lagi.</p>
<section><h2>1. Siapkan lalu mulai</h2><form id="uji"><div class="grid">
<label>ID uji<input name="id" value="UJI-001" required pattern="[A-Za-z0-9_\-]{1,28}"></label>
<label>Bentuk gelombang<select name="wave"><option value="sinus">Sinus</option><option value="latar">Tanpa stimulus</option><option value="pink">Pink noise</option></select></label>
<label>Frekuensi generator (Hz)<input name="hz" type="number" min="0" max="20000" step="any" value="1000" required></label>
<label>Jarak (m)<input name="m" type="number" min=".05" max="30" step="any" value="1" required></label>
<label>Target level (dBZ)<input name="target" type="number" min="0" max="130" step="any" value="70" required></label>
<label>Slot INMP441<select name="slot"><option value="0">Kiri (L/R ke GND)</option><option value="1">Kanan (L/R ke 3,3 V)</option></select></label>
<label>Offset tetap (dB)<input name="offset" id="offset" type="number" min="-40" max="40" step="any" value="0" required></label>
</div><small>Jika tidak ada nada tunggal, frekuensi otomatis 0. Untuk uji latar, masukkan target 0. Jangan mengubah offset selama uji.</small><button id="mulai">Mulai Uji 60 Detik</button></form>
<progress id="bar" value="0" max="60"></progress><p id="status" role="status">Menghubungkan…</p><p id="angka"></p></section>
<section><h2>2. Bandingkan titik uji</h2><p>Pilih pembobotan yang sama dengan SLM acuan. Masukkan hasil acuan dari interval yang sama. Ambil batas bawah, batas atas, dan maksimum U95 dari spesifikasi untuk uji dan kelas yang sesuai.</p>
<form id="nilai"><div class="grid"><label>Pembobotan<select id="weight"><option value="a">A</option><option value="c">C</option><option value="z">Z</option></select></label>
<label>Leq acuan (dB)<input id="ref" type="number" step="any"></label><label>U95 pengujian (dB)<input id="u" type="number" step="any" min="0"></label></div>
<div class="grid"><label>Kelas 1 minimum (dB)<input id="lo1" type="number" step="any"></label><label>Kelas 1 maksimum (dB)<input id="hi1" type="number" step="any"></label><label>Kelas 1 maksimum U95<input id="u1" type="number" min="0" step="any"></label>
<label>Kelas 2 minimum (dB)<input id="lo2" type="number" step="any"></label><label>Kelas 2 maksimum (dB)<input id="hi2" type="number" step="any"></label><label>Kelas 2 maksimum U95<input id="u2" type="number" min="0" step="any"></label></div>
<label>Rujukan metode dan batas uji<input id="source" placeholder="Contoh: nomor tabel, edisi dan parameter"></label>
<label><input id="confirmRef" type="checkbox" style="width:auto"> Acuan memakai pembobotan dan jendela yang sama. Metode sesuai dengan batas yang dimasukkan.</label></form>
<p id="hasil" aria-live="polite"></p><small>Ini penilaian satu titik dengan batas masukan, bukan penetapan kelas instrumen. IEC 61672 tidak memiliki Kelas 3.</small><button id="export" disabled>Unduh CSV Per Detik</button><button id="summary" disabled>Unduh Ringkasan Uji</button></section>
<script>
const $=id=>document.getElementById(id), num=id=>$(id).value.trim()===''?NaN:Number($(id).value);
let live=null, seeded=false, meta=null, clock='';
function evaluate(){
 if(!live||live.stage!==3)return ['Belum bisa dinilai: data uji tidak valid atau belum lengkap.',NaN];
 const ref=num('ref'),d=Number(live[$('weight').value])-ref,u=num('u');
 if(!Number.isFinite(d)||!Number.isFinite(u)||u<0||!$('source').value.trim()||!$('confirmRef').checked)
  return ['Belum bisa dinilai: lengkapi acuan, U95, dan rujukan uji.',d];
 const test=i=>{
  const lo=num('lo'+i),hi=num('hi'+i),max=num('u'+i);
  if(![lo,hi,max].every(Number.isFinite)||lo>hi||max<0)return null;
  return d>=lo&&d<=hi&&u<=max;
 };
 const a=test(1), b=test(2);
 const result=a===true?'Memenuhi batas uji Kelas 1':b===true?(a===false?'Hanya memenuhi batas uji Kelas 2':'Memenuhi batas uji Kelas 2. Kelas 1 belum dinilai.'):a===false&&b===false?'Tidak memenuhi kedua batas uji':'Belum bisa diputuskan untuk kedua kelas. Lengkapi batasnya.';
 return [result+' · galat '+d.toFixed(2)+' dB',d];
}
$('nilai').addEventListener('input',()=>{$('hasil').textContent=evaluate()[0]});
$('uji').wave.onchange=()=>{$('uji').hz.value=$('uji').wave.value==='sinus'?'1000':'0';if($('uji').wave.value==='latar')$('uji').target.value='0'};
$('uji').onsubmit=async e=>{
 e.preventDefault();
 if(live&&live.stage>=3&&!confirm('Uji baru mengganti hasil di perangkat. Sudah unduh hasil sebelumnya?'))return;
 $('mulai').disabled=true;
 try{
 const data=new URLSearchParams(new FormData(e.target)),stamp=new Date().toISOString();
 const r=await fetch('/mulai',{method:'POST',body:data}); if(!r.ok)throw Error(await r.text());
 meta=Object.fromEntries(data);clock=stamp;$('confirmRef').checked=false;$('ref').value='';
 }catch(err){$('status').textContent=err.message;$('mulai').disabled=false;}
};
$('export').onclick=()=>location.assign('/data.csv');
function csv(v){return '"'+String(v??'').replaceAll('"','""')+'"'}
$('summary').onclick=()=>{
 if(!live||live.stage<3)return;
 const [result,error]=evaluate();
 const keys=['id','waktu_pc_perintah_utc','bentuk','hz_generator','jarak_m','target_dbz','slot','durasi_perangkat_ms','detik_terekam','clip','overrun','galat_i2s','jendela_buruk','offset_db','laeq_60s_dba','lceq_60s_dbc','lzeq_60s_dbz','bobot','acuan_db','galat_db','u95_db','k1_min','k1_max','k1_u95max','k2_min','k2_max','k2_u95max','rujukan','hasil'];
 const safe=s=>/^[=+@\-\t\r\n]/.test(s)?"'"+s:s;
 const values=[meta?.id,clock,meta?.wave,meta?.hz,meta?.m,meta?.target,meta?.slot,live.elapsed_ms,live.seconds,live.clips,live.overruns,live.errors,live.bad_windows,live.offset_db,live.stage===3?live.a:'',live.stage===3?live.c:'',live.stage===3?live.z:'',$('weight').value,$('ref').value,Number.isFinite(error)?error.toFixed(3):'',$('u').value,$('lo1').value,$('hi1').value,$('u1').value,$('lo2').value,$('hi2').value,$('u2').value,safe($('source').value),result];
 const link=document.createElement('a');link.href=URL.createObjectURL(new Blob([keys.join(',')+'\n'+values.map(csv).join(',')+'\n'],{type:'text/csv;charset=utf-8'}));link.download=(meta?.id??'Sonometri')+'-ringkasan.csv';link.click();setTimeout(()=>URL.revokeObjectURL(link.href),1000);
};
async function poll(){try{
 const r=await fetch('/status',{cache:'no-store'});if(!r.ok)throw Error();live=await r.json();
 if(!seeded){$('offset').value=live.offset_db;seeded=true;}
 $('bar').value=live.seconds;
 $('status').textContent=!live.mic?'I2S tidak siap.': ['Siap. Nyalakan sumber, tunggu stabil, lalu mulai.','Menyiapkan…','Merekam '+live.seconds+' dari 60 detik.','Rekaman selesai.','Rekaman tidak valid. Cek slot, clipping dan gangguan data.'][live.stage]
 + ' Clip: '+live.clips+' · Overrun: '+live.overruns+' · Jendela bermasalah: '+live.bad_windows;
 $('angka').textContent=(live.stage===3?'LAeq '+live.a+' dBA · LCeq '+live.c+' dBC · LZeq '+live.z+' dBZ. ':'')+
 (live.profile_saved?'Ada profil tersimpan pada perangkat.':'Tidak ada profil kalibrasi tersimpan.');
 $('mulai').disabled=!live.mic||live.stage===1||live.stage===2;
 $('export').disabled=$('summary').disabled=live.stage<3;
 $('hasil').textContent=evaluate()[0];
 }catch{$('status').textContent='Koneksi terputus. Sambungkan kembali ke Wi-Fi Sonometri-Testing.';$('mulai').disabled=true;$('export').disabled=$('summary').disabled=true;}
 setTimeout(poll,500);
}poll();
</script></html>
)SONO";
