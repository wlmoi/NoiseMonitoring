%% SUARA Acoustic Filter Coefficient Design & Verification (MATLAB Reference)
% Mirrors ESP32/tools/coefficient_generation/design_filters.py
% Sampling rate: 48,000 Hz
% Standards: IEC 61672-1 (A/C/Z frequency weighting), IEC 61260-1 (base-10 1/3-octave)
%
% Requires Signal Processing Toolbox.

fs = 48000;
f1 = 20.598997;
f2 = 107.65265;
f3 = 737.86223;
f4 = 12194.217;

G = 10^(3/10);
k_idx = -17:13; % 31 bands: 20 Hz to 20 kHz
fc_exact = 1000 * G.^(k_idx / 3);

%% 1. Analytical IEC 61672-1 A-weighting and C-weighting
iec_c_db = @(f) 20*log10((f4^2 * f.^2) ./ ((f.^2 + f1^2) .* (f.^2 + f4^2))) - ...
                20*log10((f4^2 * 1000^2) / ((1000^2 + f1^2) * (1000^2 + f4^2)));

iec_a_db = @(f) 20*log10((f4^2 * f.^4) ./ ((f.^2 + f1^2) .* sqrt((f.^2 + f2^2).*(f.^2 + f3^2)) .* (f.^2 + f4^2))) - ...
                20*log10((f4^2 * 1000^4) / ((1000^2 + f1^2) * sqrt((1000^2 + f2^2)*(1000^2 + f3^2)) * (1000^2 + f4^2)));

%% 2. Continuous DC Blocker (3 Hz 2nd-order Butterworth HPF)
[z_dc, p_dc, k_dc] = butter(2, 3.0 / (fs/2), 'high');
sos_dc = zp2sos(z_dc, p_dc, k_dc);
H_dc = freqz(sos_dc, fc_exact, fs);
fprintf('DC blocker max attenuation 20 Hz - 20 kHz: %.5f dB\n', max(abs(20*log10(abs(H_dc)))));

%% 3. Prototype Bilinear A & C Filters (see design_filters.py for HF warping compensator)
w1 = 2*pi*f1; w2 = 2*pi*f2; w3 = 2*pi*f3; w4 = 2*pi*f4;
[zd_c, pd_c, kd_c] = bilinear([0; 0], [-w1; -w1; -w4; -w4], w4^2, fs);
sos_c_proto = zp2sos(zd_c, pd_c, kd_c);
H_c1k = abs(freqz(sos_c_proto, 1000, fs));
sos_c_proto(1, 1:3) = sos_c_proto(1, 1:3) / H_c1k;

[zd_a, pd_a, kd_a] = bilinear([0; 0; 0; 0], [-w1; -w1; -w2; -w3; -w4; -w4], w4^2, fs);
sos_a_proto = zp2sos(zd_a, pd_a, kd_a);
H_a1k = abs(freqz(sos_a_proto, 1000, fs));
sos_a_proto(1, 1:3) = sos_a_proto(1, 1:3) / H_a1k;

%% 4. Shared 2x Anti-Aliasing Decimator (8th-order Elliptic, 0.01 dB ripple, 90 dB stopband)
[z_dec, p_dec, k_dec] = ellip(8, 0.01, 90, 0.36, 'low');
sos_dec = zp2sos(z_dec, p_dec, k_dec);

%% 5. 31-Band 1/3-Octave Multirate Filter Bank
fprintf('\nBand |  fc (Hz)  | Stage | Stage fs | Gain(fc) | Gain(f1) | Gain(f2)\n');
fprintf('-----+-----------+-------+----------+----------+----------+---------\n');
for i = 1:length(fc_exact)
    fc = fc_exact(i);
    f1_b = fc * G^(-1/6);
    f2_b = fc * G^(+1/6);
    if fc >= 2900, stage = 0;
    elseif fc >= 1450, stage = 1;
    elseif fc >= 725, stage = 2;
    elseif fc >= 360, stage = 3;
    elseif fc >= 180, stage = 4;
    elseif fc >= 90, stage = 5;
    else, stage = 6;
    end
    fs_s = fs / (2^stage);
    wn = [f1_b, min(f2_b, 0.985*fs_s/2)] / (fs_s/2);
    [zb, pb, kb] = butter(3, wn, 'bandpass');
    sos_b = zp2sos(zb, pb, kb);
    H_tot = @(f) abs(freqz(sos_b, f, fs_s)) .* prod(arrayfun(@(s) abs(freqz(sos_dec, f, fs/(2^s))), 0:(stage-1)));
    g_fc = 20*log10(H_tot(fc));
    sos_b(1, 1:3) = sos_b(1, 1:3) * 10^(-g_fc/20);
    fprintf('%4d | %9.2f | %5d | %8.0f | %8.4f | %8.3f | %8.3f\n', ...
        i-1, fc, stage, fs_s, 20*log10(H_tot(fc)), 20*log10(H_tot(f1_b)), 20*log10(H_tot(f2_b)));
end
