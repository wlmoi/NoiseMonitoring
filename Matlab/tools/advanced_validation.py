"""Generate and audit advanced stimuli / synthetic fault fixtures; audit actual captures separately."""
import argparse, csv, hashlib, html, math, wave
from pathlib import Path
import numpy as np
import matplotlib
matplotlib.use('Agg')
import matplotlib.pyplot as plt
from scipy.io import wavfile
ROOT=Path(__file__).resolve().parents[1]; FS=48000
B=np.genfromtxt(ROOT/'band_definition.csv',delimiter=',',names=True,encoding='utf-8')
NOM=np.array(B['Nominal_Hz']); LO=np.array(B['Lower_Hz']); HI=np.array(B['Upper_Hz'])
A=10**(-.5/20)

def write_csv(p, rows):
    p.parent.mkdir(parents=True,exist_ok=True)
    with p.open('w',newline='',encoding='utf-8') as f:
        w=csv.DictWriter(f,fieldnames=list(rows[0]));w.writeheader();w.writerows(rows)

def read_csv(p):
    with p.open(encoding='utf-8-sig',newline='') as f:return list(csv.DictReader(f))

def write(p,x,fs=FS):
    p.parent.mkdir(parents=True,exist_ok=True); wavfile.write(p,fs,np.round(np.clip(x,-1,32767/32768)*32768).astype(np.int16))

def tone(f,fs=FS,d=6,amp=A):
    t=np.arange(round(fs*d))/fs; return amp*np.sin(2*np.pi*f*t)

def fade(x,fs=FS):
    x=x.copy(); k=round(.05*fs); r=.5-.5*np.cos(np.pi*np.arange(k)/k); x[:k]*=r;x[-k:]*=r[::-1];return x

def band(f):
    i=np.flatnonzero((LO<=f)&(f<HI));return float(NOM[i[0]]) if len(i) else float('nan')

def generate():
    edge=[]
    for f in [1100,1140,1390,1440,17500,18100]:
        p=f'wav/advanced/edge_{f}Hz.wav';write(ROOT/p,fade(tone(f)))
        edge.append(dict(File=p,Target_Hz=f,ExpectedBand_Hz=band(f),ExpectedFlag='TONE_OK',Purpose='Adjacent-band assignment test'))
    write_csv(ROOT/'advanced_stimuli.csv',edge)
    x=tone(1000,amp=.2); t=np.arange(len(x))/FS
    cases=[('clean_1k',x,'TONE_OK'),('wrong_clock_1k_as_1600',tone(1000,fs=30000,d=8,amp=.2),'FREQUENCY_MISMATCH'),('clipping_1k',2.2*np.sin(2*np.pi*1000*t),'CLIPPING'),('harmonic_1k',x+.09*np.sin(2*np.pi*3000*t),'DISTORTION_OR_INTERFERENCE'),('hf_spur_19k',x+.12*np.sin(2*np.pi*19000*t),'DISTORTION_OR_INTERFERENCE'),('no_signal',np.zeros(len(x)),'NO_SIGNAL')]
    rows=[]
    for name,y,flag in cases:
        p=f'fixtures/{name}.wav';write(ROOT/p,y)
        rows.append(dict(File=p,Target_Hz=1000,ExpectedBand_Hz=1000,ExpectedFlag=flag,Purpose='SYNTHETIC regression fixture; not a microphone measurement'))
    write_csv(ROOT/'fixture_manifest.csv',rows)

def read_pcm(p):
    fs,x=wavfile.read(p); dtype=x.dtype
    if x.ndim!=1: raise ValueError('Use mono WAV; separate channels without normalization first')
    if dtype.kind=='i':
        maxv=2**(dtype.itemsize*8-1); y=x.astype(float)/maxv; clip=np.mean((x==np.iinfo(dtype).min)|(x==np.iinfo(dtype).max))
    elif dtype.kind=='f': y=x.astype(float);clip=np.mean(np.abs(y)>=1)
    else: raise ValueError('Use signed PCM or float WAV')
    if not np.all(np.isfinite(y)):raise ValueError('Nonfinite samples')
    return fs,y,clip

def db(v):return float(20*np.log10(max(v,1e-15)))

def metrics(p,target,start=1,duration=4,actual_fs=None):
    fs,y,_=read_pcm(p); fs_h=fs if actual_fs is None else float(actual_fs)
    if fs_h<=0:raise ValueError('Actual sample rate must be positive')
    a=round(start*fs_h); n=round(duration*fs_h); x=y[a:a+n]
    if a<0 or n<fs_h/2 or len(x)!=n:raise ValueError('Requested steady window outside recording (minimum 0.5s)')
    clip=float(np.mean(np.abs(x)>=.999)); dc=float(np.mean(x));x=x-dc
    rms=np.sqrt(np.mean(x*x));w=np.hanning(n);f=np.fft.rfftfreq(n,1/fs_h);X=np.fft.rfft(x*w);amp=2*np.abs(X)/sum(w);amp[0]/=2
    P=np.abs(X)**2;P[1:-1 if n%2==0 else None]*=2;total=sum(P);peak=float(f[1+np.argmax(P[1:])]) if rms>1e-10 else float('nan')
    energies=np.array([sum(P[(f>=l)&(f<h)]) if h<=fs_h/2 else np.nan for l,h in zip(LO,HI)])
    dom=float(NOM[np.nanargmax(energies)]) if total>0 and np.any(np.isfinite(energies)) else float('nan')
    k=np.where(NOM==band(target))[0]; share=float(100*energies[k[0]]/total) if len(k) and total>0 else float('nan')
    hf=float(100*sum(P[f>=16000])/total) if total>0 else float('nan')
    err=float(100*(peak-target)/target);fit=float('nan'); residual=float('nan')
    if np.isfinite(peak):
        # Estimate frequency using Hann peak interpolation, then fit a single sine to the steady window.
        j=1+np.argmax(P[1:]); delta=0
        if 0<j<len(P)-1:
            z=np.log(np.maximum(P[j-1:j+2],1e-300));den=z[0]-2*z[1]+z[2]
            if den!=0:delta=np.clip(.5*(z[0]-z[2])/den,-.5,.5)
        freq=(j+delta)*fs_h/n; tt=np.arange(n)/fs_h
        # Refine frequency on a 1-second subset; compute residual on the same subset.
        from scipy.optimize import minimize_scalar
        m=min(n,round(fs_h));tt=tt[:m]; yy=x[:m]
        def calc(q):
            D=np.column_stack((np.sin(2*np.pi*q*tt),np.cos(2*np.pi*q*tt),np.ones(m))); r=yy-D@np.linalg.lstsq(D,yy,rcond=None)[0];return np.mean(r*r)
        q=minimize_scalar(calc,bounds=(max(.01,freq-fs_h/n),min(fs_h/2,freq+fs_h/n)),method='bounded',options={'xatol':1e-5}).x
        ratio=calc(q)/max(np.var(yy),1e-30);fit=100*(1-ratio);residual=10*np.log10(max(ratio,1e-30))
    if target>=fs_h/2 or (len(k) and HI[k[0]]>fs_h/2):flag='BAND_UNAVAILABLE'
    elif rms<=1e-10:flag='NO_SIGNAL'
    elif clip>0:flag='CLIPPING'
    elif abs(err)>1 or dom!=band(target):flag='FREQUENCY_MISMATCH'
    elif fit<95:flag='DISTORTION_OR_INTERFERENCE'
    else:flag='TONE_OK'
    return dict(Header_Fs_Hz=fs,Analysis_Fs_Hz=fs_h,FFT_Bin_Hz=fs_h/n,Target_Hz=target,FFT_Peak_Hz=peak,Error_pct=err,ExpectedBand_Hz=band(target),DominantBand_Hz=dom,TargetEnergy_pct=share,RMS_dBFS=db(rms),Peak_dBFS=db(np.max(np.abs(x+dc))),NearClip_pct=100*clip,DC_FS=dc,SineFit_pct=fit,Residual_dB=residual,Above16k_pct=hf,Flag=flag), (f,amp)

def report(out,rows,title):
    out.mkdir(parents=True,exist_ok=True);write_csv(out/'summary.csv',rows)
    keys=list(rows[0]); esc=lambda a:html.escape(str(a));fmt=lambda a:f'{a:.5g}' if isinstance(a,float) else a
    header=''.join(f'<th>{esc(k)}</th>' for k in keys)
    body=''.join('<tr>'+''.join(f'<td>{esc(fmt(r.get(k,"")))}</td>' for k in keys)+'</tr>' for r in rows)
    (out/'report.html').write_text(f'<!doctype html><meta charset="utf-8"><title>{esc(title)}</title><style>body{{font:15px system-ui;margin:32px;color:#172a42}}table{{border-collapse:collapse;font-size:12px}}th,td{{border:1px solid #ccd5dd;padding:7px;text-align:left}}th{{background:#e9eef4;position:sticky;top:0}}.scroll{{overflow:auto}}img{{max-width:100%}}</style><h1>{esc(title)}</h1><p>Digital diagnostic flags only. TONE_OK does not establish acoustic calibration, IEC compliance, or B200 accuracy. Missing files are not substituted.</p><p><a href="summary.csv">Download CSV</a></p><div class="scroll"><table>{header}{body}</table></div>'+(' <h2>Actual WAV FFT spectra</h2><img src="fft.png" alt="FFT spectra">' if (out/'fft.png').exists() else ''),encoding='utf-8')

def plot(out,spectra):
    if not spectra:return
    fig,axes=plt.subplots(math.ceil(len(spectra)/3),3,figsize=(13,3*math.ceil(len(spectra)/3)),squeeze=False)
    for ax in axes.flat:ax.set_visible(False)
    for ax,(name,(f,a)) in zip(axes.flat,spectra):
        ax.set_visible(True);ax.semilogx(f[1:],20*np.log10(np.maximum(a[1:],1e-8)));ax.set(xlim=(15,max(f)),ylim=(-140,5),title=name,xlabel='Hz',ylabel='dBFS peak/bin');ax.grid(alpha=.25)
    fig.tight_layout();fig.savefig(out/'fft.png',dpi=150);plt.close(fig)

def verify():
    out=ROOT/'evidence/advanced';out.mkdir(exist_ok=True);rows=[];spectra=[]
    for manifest in ['advanced_stimuli.csv','fixture_manifest.csv']:
        for r in read_csv(ROOT/manifest):
            p=ROOT/r['File'];m,s=metrics(p,float(r['Target_Hz']));ok=m['Flag']==r['ExpectedFlag']
            if manifest=='advanced_stimuli.csv':ok=ok and abs(m['FFT_Peak_Hz']-float(r['Target_Hz']))<=.125 and m['TargetEnergy_pct']>=99.9 and abs(m['RMS_dBFS']+3.5103)<=.02
            rows.append(dict(File=r['File'],DataType='DIGITAL_STIMULUS' if manifest=='advanced_stimuli.csv' else 'SYNTHETIC_FIXTURE',ExpectedFlag=r['ExpectedFlag'],**m,RegressionPass=bool(ok),SHA256=hashlib.sha256(p.read_bytes()).hexdigest()));spectra.append((p.stem,s))
    plot(out,spectra);report(out,rows,'Advanced digital and synthetic regression evidence');assert all(r['RegressionPass'] for r in rows);print(f'{len(rows)}/{len(rows)} advanced regression cases passed')

def captures(plan):
    out=ROOT/'results/capture_audit';out.mkdir(parents=True,exist_ok=True);rows=[];spectra=[]
    for r in read_csv(plan):
        row=dict(Test_ID=r['Test_ID'],Stimulus=r['Stimulus'],DUT=r['DUT'],Reference=r['Reference']); target=float(r['Target_Hz']);start=float(r['Start_s']);duration=float(r['Duration_s']);
        for label,key in [('DUT','DUT'),('REF','Reference')]:
            try:
                p=ROOT/r[key] if r[key] else None
                if p is not None and not p.resolve().is_relative_to((ROOT/'recordings').resolve()):raise ValueError('Capture path must be inside recordings/')
                if p is None or not p.is_file():raise FileNotFoundError('Capture not supplied')
                actual=float(r[label+'_MeasuredFs_Hz']) if r[label+'_MeasuredFs_Hz'].strip() else None
                m,s=metrics(p,target,start,duration,actual);row.update({label+'_'+k:v for k,v in m.items()});spectra.append((r['Test_ID']+' '+label,s))
            except (ValueError,OSError) as e:row[label+'_Flag']='NOT_TESTED' if isinstance(e,FileNotFoundError) else 'INPUT_ERROR';row[label+'_Note']=str(e)
        # These are raw digital level differences only, not SPL response.
        row['DUT_minus_REF_dBFS']=row.get('DUT_RMS_dBFS',np.nan)-row.get('REF_RMS_dBFS',np.nan)
        rows.append(row)
    # Union keys for mixed missing/available rows.
    keys=list(dict.fromkeys(k for r in rows for k in r));rows=[{k:r.get(k,'') for k in keys} for r in rows]
    if (out/'fft.png').exists():(out/'fft.png').unlink()
    plot(out,spectra[:12]);report(out,rows,'Hardware capture audit (user-supplied recordings only; first 12 available spectra plotted)');print(f'Report: {out / "report.html"}')

if __name__=='__main__':
    ap=argparse.ArgumentParser();ap.add_argument('mode',choices=['generate','verify','capture']);ap.add_argument('--plan',type=Path,default=ROOT/'capture_plan.csv');a=ap.parse_args()
    if a.mode=='generate':generate();verify()
    elif a.mode=='verify':verify()
    else:captures(a.plan)
