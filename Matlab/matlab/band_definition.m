function B = band_definition()
% Base-10 one-third-octave geometry; not an IEC filter compliance claim.
n = (-17:13)';
nominal = [20 25 31.5 40 50 63 80 100 125 160 200 250 315 400 500 630 800 1000 1250 1600 2000 2500 3150 4000 5000 6300 8000 10000 12500 16000 20000]';
fc = 1000*10.^(n/10);
B = table(nominal,fc,fc/10^0.05,fc*10^0.05,nominal>=63 & nominal<=8000, ...
    'VariableNames',{'Nominal_Hz','Exact_Hz','Lower_Hz','Upper_Hz','B200_Core'});
end
