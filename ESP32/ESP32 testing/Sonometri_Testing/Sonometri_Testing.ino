#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <driver/i2s_std.h>
#include <driver/gpio.h>
#include <Preferences.h>
#include <atomic>
#include "acoustic_dsp.h"
#include "page.h"

using namespace suara_dsp;
static constexpr uint32_t FS = kSampleRateHz, NSEC = 60;
static constexpr int PIN_BCLK=40, PIN_WS=41, PIN_SD=1;
static AcousticMeter meter;
static WebServer web(80);
static i2s_chan_handle_t rx;
static SemaphoreHandle_t mx;
enum Stage {IDLE, ARMING, RUN, DONE, INVALID};
static Stage stage=IDLE;
static bool micReady=false, profileFound=false;
static float offsetDb=0;
static String runId, wave;
static int slot=0;
static double hz=0, metres=0, target=0;
static uint32_t count=0, t0=0, elapsed=0, errors=0, invalid=0;
static std::atomic<uint32_t> overruns{0};
static uint32_t overruns0=0, dropped=0;
struct Row {float a,c,z,fast,slow,peak,tone,h2; uint32_t n,clips; bool signal,over,under;};
static Row rows[NSEC];
static double ea=0,ec=0,ez=0;
static uint32_t total=0,clips=0;

static bool IRAM_ATTR onQueueOverflow(i2s_chan_handle_t, i2s_event_data_t*, void*) {
  overruns.fetch_add(1,std::memory_order_relaxed); return false;
}
static bool setupMic(){
  gpio_reset_pin((gpio_num_t)PIN_BCLK); gpio_reset_pin((gpio_num_t)PIN_WS);
  gpio_reset_pin((gpio_num_t)PIN_SD); gpio_set_pull_mode((gpio_num_t)PIN_SD,GPIO_PULLDOWN_ONLY);
  i2s_chan_config_t c=I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0,I2S_ROLE_MASTER);
  c.dma_desc_num=16; c.dma_frame_num=256;
  if(i2s_new_channel(&c,nullptr,&rx)!=ESP_OK) return false;
  i2s_std_config_t s={};
  s.clk_cfg=I2S_STD_CLK_DEFAULT_CONFIG(FS);
  s.slot_cfg=I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT,I2S_SLOT_MODE_STEREO);
  s.gpio_cfg.mclk=I2S_GPIO_UNUSED; s.gpio_cfg.bclk=(gpio_num_t)PIN_BCLK;
  s.gpio_cfg.ws=(gpio_num_t)PIN_WS; s.gpio_cfg.din=(gpio_num_t)PIN_SD; s.gpio_cfg.dout=I2S_GPIO_UNUSED;
  s.slot_cfg.slot_mask=I2S_STD_SLOT_BOTH;
  i2s_event_callbacks_t cb={}; cb.on_recv_q_ovf=onQueueOverflow;
  return i2s_channel_init_std_mode(rx,&s)==ESP_OK &&
         i2s_channel_register_event_callback(rx,&cb,nullptr)==ESP_OK &&
         i2s_channel_enable(rx)==ESP_OK;
}
struct Goertzel {
  double coeff=0,a=0,b=0; bool active=false;
  void set(double f){active=f>0 && f<FS/2; coeff=active?2*cos(2*PI*f/FS):0; a=b=0;}
  void add(double x){if(active){double c=x+coeff*a-b;b=a;a=c;}}
  float db(){double p=fmax(0.0,a*a+b*b-coeff*a*b); return active?10*log10(fmax(1e-20,4*p/(double(FS)*FS))):NAN;}
};
static double leq(double e){return total?10*log10(e/total):NAN;}
static void worker(void*){
  static int32_t stereo[512],pcm[256];
  Goertzel tone,harm; uint32_t filled=0, warm=0, idx=0; int inSlot=0; double freq=0;
  for(;;){
    size_t bytes=0;
    esp_err_t err=i2s_channel_read(rx,stereo,sizeof(stereo),&bytes,100);
    xSemaphoreTake(mx,portMAX_DELAY);
    Stage cur=stage;
    if(cur==ARMING){
      meter.reset(); meter.setCalibrationOffsetDb(offsetDb,profileFound);
      filled=idx=0; warm=FS; inSlot=slot; freq=hz;
      tone.set(freq); harm.set(2*freq); t0=millis(); overruns0=overruns.load();
      stage=cur=RUN;
    }
    if(cur==RUN && (err!=ESP_OK || !bytes || bytes%8)){
      ++errors; stage=INVALID; elapsed=millis()-t0; cur=INVALID;
    }
    xSemaphoreGive(mx);
    if(cur!=RUN) continue;
    size_t pos=0, end=bytes/8;
    // One second of filter settling; excluded from the 60 measured seconds.
    if(warm){
      size_t n=min(size_t(warm),end);
      for(size_t i=0;i<n;++i) pcm[i]=stereo[2*i+inSlot];
      meter.processI2sBlock(pcm,n); warm-=n; pos+=n;
      if(!warm){meter.finalizeWindow(); xSemaphoreTake(mx,portMAX_DELAY); t0=millis(); xSemaphoreGive(mx);}
    }
    while(pos<end && idx<NSEC){
      size_t n=min(end-pos,size_t(FS-filled));
      for(size_t i=0;i<n;++i){
        pcm[i]=stereo[2*(pos+i)+inSlot];
        double x=(pcm[i]>>8)/8388608.0;
        tone.add(x); harm.add(x);
      }
      meter.processI2sBlock(pcm,n); filled+=n; pos+=n;
      if(filled!=FS) continue;
      const auto s=meter.finalizeWindow();
      Row row={s.laeq_1s_db,s.lceq_1s_db,s.lzeq_1s_db,s.laf_db,s.las_db,s.lc_peak_db,
               tone.db(),harm.db(),s.sample_count,s.clip_count,s.signal_ok,s.overload,s.underrange};
      filled=0; tone.set(freq); harm.set(2*freq);
      xSemaphoreTake(mx,portMAX_DELAY);
      rows[idx++]=row; count=idx; elapsed=millis()-t0;
      dropped=overruns.load()-overruns0;
      total+=row.n; clips+=row.clips;
      ea+=row.n*pow(10,row.a/10.0); ec+=row.n*pow(10,row.c/10.0); ez+=row.n*pow(10,row.z/10.0);
      invalid+=!s.valid||!row.signal||row.over||row.n!=FS;
      if(idx==NSEC) stage=(dropped||invalid||elapsed<59750||elapsed>60250)?INVALID:DONE;
      xSemaphoreGive(mx);
    }
  }
}
static bool scalar(const char* key,double low,double high,double &v){
  if(!web.hasArg(key))return false;
  String a=web.arg(key); char* end=nullptr; v=strtod(a.c_str(),&end);
  return end!=a.c_str() && *end=='\0' && isfinite(v) && v>=low && v<=high;
}
static String num(double v,int d=3){return isfinite(v)?String(v,d):String("");}
static void status(){
  char b[420]; xSemaphoreTake(mx,portMAX_DELAY);
  snprintf(b,sizeof(b),"{\"stage\":%d,\"mic\":%d,\"seconds\":%u,\"elapsed_ms\":%u,\"clips\":%u,\"overruns\":%u,\"errors\":%u,\"bad_windows\":%u,\"profile_saved\":%d,\"offset_db\":%.3f,\"a\":\"%s\",\"c\":\"%s\",\"z\":\"%s\"}",
    int(stage),int(micReady),count,elapsed,clips,dropped,errors,invalid,int(profileFound),offsetDb,
    num(leq(ea)).c_str(),num(leq(ec)).c_str(),num(leq(ez)).c_str());
  xSemaphoreGive(mx); web.sendHeader("Cache-Control","no-store"); web.send(200,"application/json",b);
}
static void start(){
  if(!micReady){ web.send(503,"text/plain","I2S tidak siap");return; }
  String id=web.arg("id"), w=web.arg("wave");
  double f,m,t,sl,o;
  bool idOk=id.length()>0&&id.length()<=28;
  for(unsigned i=0;i<id.length();++i) idOk=idOk && (isalnum((unsigned char)id[i])||id[i]=='_'||id[i]=='-');
  if(!idOk || (w!="sinus"&&w!="latar"&&w!="pink") ||
    !scalar("hz",0,20000,f) || (w=="sinus"&&f<20) || (w!="sinus"&&f!=0) ||
    !scalar("m",0.05,30,m)||!scalar("target",0,130,t)||!scalar("slot",0,1,sl)||(sl!=0&&sl!=1)||
    !scalar("offset",-40,40,o)){web.send(400,"text/plain","Isi ID, bentuk, frekuensi, jarak, target, slot dan offset dengan benar.");return;}
  xSemaphoreTake(mx,portMAX_DELAY);
  if(stage==RUN||stage==ARMING){xSemaphoreGive(mx);web.send(409,"text/plain","Uji masih berjalan.");return;}
  runId=id; wave=w; hz=f; metres=m; target=t; slot=int(sl); offsetDb=o;
  total=clips=invalid=errors=dropped=count=elapsed=0; ea=ec=ez=0; stage=ARMING;
  xSemaphoreGive(mx); web.send(200,"text/plain","Uji diterima.");
}
static void dataCsv(){
  xSemaphoreTake(mx,portMAX_DELAY);
  if(stage!=DONE&&stage!=INVALID){xSemaphoreGive(mx);web.send(409,"text/plain","Belum ada hasil selesai.");return;}
  String csv; csv.reserve(11000);
  csv="id,bentuk,hz_generator,jarak_m,target_dbz,slot_i2s,offset_db,detik_uji,jumlah_sampel,laeq_dba,lceq_dbc,lzeq_dbz,laf_dba,las_dba,lcpeak_dbc,nada_target_dbfs_peak,harmonik_2_dbfs_peak,clip,sinyal_ok,overload,bawah_rentang\n";
  char b[320];
  for(uint32_t i=0;i<count;++i){
    const auto&r=rows[i];
    snprintf(b,sizeof(b),"%s,%s,%.3f,%.3f,%.2f,%d,%.3f,%u,%u,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%s,%s,%u,%d,%d,%d\n",
    runId.c_str(),wave.c_str(),hz,metres,target,slot,offsetDb,i+1,r.n,r.a,r.c,r.z,r.fast,r.slow,r.peak,
    num(r.tone).c_str(),num(r.h2).c_str(),r.clips,int(r.signal),int(r.over),int(r.under));
    csv+=b;
  }
  String name=runId+"-per-detik.csv"; xSemaphoreGive(mx);
  web.sendHeader("Content-Disposition","attachment; filename=\""+name+"\"");
  web.send(200,"text/csv; charset=utf-8",csv);
}
void setup(){
  Serial.begin(115200);
  mx=xSemaphoreCreateMutex();
  if(!mx){Serial.println("Mutex allocation failed");return;}
  Preferences prefs;
  if(prefs.begin("suara_cal",true)){offsetDb=prefs.getFloat("offset_db",0);profileFound=prefs.getBool("user_cal",false);prefs.end();}
  if(!isfinite(offsetDb)||fabs(offsetDb)>40){offsetDb=0;profileFound=false;}
  micReady=setupMic();
  if(micReady)micReady=xTaskCreatePinnedToCore(worker,"slm-test",8192,nullptr,4,nullptr,1)==pdPASS;
  WiFi.mode(WIFI_AP); WiFi.softAP("Sonometri-Testing","sonometri60");
  web.on("/",HTTP_GET,[]{web.sendHeader("Cache-Control","no-store");web.send_P(200,"text/html; charset=utf-8",PAGE);});
  web.on("/status",HTTP_GET,status); web.on("/mulai",HTTP_POST,start); web.on("/data.csv",HTTP_GET,dataCsv);
  web.begin(); Serial.print("Buka http://");Serial.println(WiFi.softAPIP());
}
void loop(){ if(mx) web.handleClient(); delay(2); }
