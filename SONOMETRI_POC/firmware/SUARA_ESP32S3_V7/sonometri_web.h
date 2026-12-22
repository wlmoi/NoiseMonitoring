#pragma once
#include <Arduino.h>
static const char kSonometriWeb[] PROGMEM = R"SONOWEB(
<!doctype html><html lang="id"><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1"><title>Sonometri PoC · B200</title>
<style>body{margin:0;background:#edf4f5;color:#112b33;font:16px system-ui}main{max-width:780px;margin:auto;padding:24px}section{background:white;border-radius:14px;padding:18px;margin:16px 0;border:1px solid #d7e4e8}.metrics{display:flex;gap:30px;flex-wrap:wrap}.metrics strong{display:block;font-size:2rem}#clock{font:700 1.8rem ui-monospace,monospace}.bands{display:grid;gap:5px}.band{display:grid;grid-template-columns:74px 1fr 70px;align-items:center;gap:7px}.track{background:#e7eff0;border-radius:4px}.bar{min-width:0;height:9px;background:#157d75;border-radius:4px}a{color:#124e73}small{display:block;color:#355966}.tag{display:inline-block;padding:2px 8px;border-radius:999px;background:#dcfce7;color:#166534;font-size:.8rem;font-weight:700}</style>
<main><h1>Sonometri PoC <span id="nid" class="tag">Node-1</span></h1>
<section><small>Jam perangkat (UTC)</small><div id="clock">--:--:-- UTC</div><p id="state">Menunggu status perangkat</p><small id="loc">Lokasi: belum terverifikasi</small><small id="ack">Antrean Preview: lokal saja</small></section>
<section><h2>Hasil 60 detik terakhir (B200)</h2><small id="interval"></small><div class="metrics"><p>LAeq <strong id="a">--</strong>dB(A)</p><p>LZeq <strong id="z">--</strong>dB(Z)</p><p>F Dom (detail) <strong id="f">--</strong>Hz</p></div></section>
<section><h2>Spektrum sepertiga oktaf (22 pita B200)</h2><small>dB SPL tanpa pembobotan, 63 Hz sampai 8 kHz</small><div class="bands" id="bands"></div></section>
<p><a href="/api/sonometri.csv">Unduh CSV B200 (22 Pita)</a></p></main>
<script>
const el=id=>document.getElementById(id), centers=[63,80,100,125,160,200,250,315,400,500,630,800,1000,1250,1600,2000,2500,3150,4000,5000,6300,8000];
const bars=centers.map(f=>{const row=document.createElement('div');row.className='band';const label=document.createElement('span');label.textContent=f+' Hz';const track=document.createElement('div');track.className='track';const bar=document.createElement('div');bar.className='bar';track.append(bar);const value=document.createElement('span');value.textContent='--';row.append(label,track,value);el('bands').append(row);return {bar,value};});
let running=false;
async function refresh(){if(running)return;running=true;try{
 const r=await fetch('/api/sonometri/status',{cache:'no-store'});if(!r.ok)throw Error('HTTP');
 const d=await r.json();
 el('nid').textContent=d.node_id||'Node-1';
 el('clock').textContent=d.clock_utc?d.clock_utc.slice(11,19)+' UTC':'--:--:-- UTC';
 el('state').textContent=d.clock_utc?'Waktu perangkat tersedia':'UTC belum sinkron';
 el('loc').textContent='Lokasi: '+(d.location||'belum terverifikasi');
 el('ack').textContent='Preview ACK: terkirim='+(d.preview_acked||0)+' · tertunda='+(d.preview_pending||0);
 el('interval').textContent=d.interval_start_utc?('Awal UTC: '+d.interval_start_utc):(d.ready?'Waktu belum sinkron':'Menunggu interval pertama');
 el('a').textContent=d.ready?d.laeq_60s.toFixed(1):'--';
 el('z').textContent=d.ready?d.lzeq_60s.toFixed(1):'--';
 el('f').textContent=(d.ready&&d.dominant_frequency_Hz!=null)?d.dominant_frequency_Hz.toFixed(1):'--';
 for(let i=0;i<bars.length;i++){const x=d.ready?d.band_db[i]:null;bars[i].bar.style.width=x==null?'0%':Math.max(0,Math.min(100,(x-30)/75*100))+'%';bars[i].value.textContent=x==null?'--':x.toFixed(1);}
}catch{el('state').textContent='Perangkat tidak merespons. Data terakhir mungkin sudah tidak baru.';}finally{running=false;}}
refresh();setInterval(refresh,1000);
</script></html>
)SONOWEB";
