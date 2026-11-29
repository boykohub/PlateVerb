// OBM-8 factory presets: 10 leads, 10 pads, 10 strings, 10 brass, 10 arpeggios.
// Each is "parameter=value" in the parameter's own units (choices by index); anything not listed is at its default.
// Matrix sources: 1 LFO1 2 LFO2 3 FENV 4 AENV 5 OSC3 7 VEL 9 KEY 10 WHEEL 12 AT 14 BREATH 16 EXPR 20 RANDOM 21 VOICE
// Matrix destinations: 1 PITCH 3 OSC2 PITCH 5/6 PW1/PW2 12 CUTOFF 13 EMPH 14 CONTOUR 15 VOLUME 16 PAN 17 MOD AMOUNT
#pragma once
#include <vector>

namespace obpresets {

struct Preset { const char* category; const char* name; const char* values; };

// shared effect settings
#define FX_CH(m)   " fxmodon=1 fxmodtype=0 chrate=0.6 chdepth=55 chdelay=7 chmix=" #m
#define FX_DL(d, f, m) " dlon=1 dlsync=1 dldiv=" #d " dlfb=" #f " dltone=5000 dlmix=" #m
#define FX_RV(t, m) " rvon=1 rvdecay=" #t " rvsize=100 rvpre=20 rvdamp=7000 rvmix=" #m

inline const std::vector<Preset>& list()
{
    static const std::vector<Preset> p = {
        // ---------------------------------------------------------------- LEADS
        { "LEADS", "Brecker Lead", "osc2tune=0.1 osc3saw=1 osc3tri=0 osc3lvl=4 osc3rng=1 osc3tune=0 mode=0 cut=900 emph=3 contour=5 fa=0.005 fd=0.6 fs=5 fr=0.3 "
                                   "aa=0.003 ad=0.5 as=9 ar=0.25 glide=0.08 glon=1 vel=50 modwave=2 modspeed=5.5 oscmod=1 "
                                   "m1src=14 m1dst=12 m1amt=40 m2src=12 m2dst=12 m2amt=25" FX_DL(7, 25, 18) FX_RV(2.2, 15) },
        { "LEADS", "Sync Scream", "osc1lvl=3 osc2lvl=9 sync=1 osc2tune=5 mode=0 cut=3500 emph=2 contour=3 fa=0.001 fd=0.8 fs=3 aa=0.002 ad=0.4 as=9 ar=0.3 "
                                  "m1src=3 m1dst=3 m1amt=20 m2src=10 m2dst=3 m2amt=30 vel=40" FX_DL(5, 30, 20) FX_RV(1.8, 12) },
        { "LEADS", "Square Solo", "osc1saw=0 osc1pul=1 osc1pw=50 osc2saw=0 osc2pul=1 osc2pw=30 osc2tune=-0.08 osc2lvl=6 cut=1500 emph=2 contour=4 fd=0.5 fs=4 "
                                  "glide=0.05 glon=1 modwave=2 modspeed=5.2 oscmod=1" FX_CH(30) FX_RV(2.0, 15) },
        { "LEADS", "Fat Lead", "osc2tune=-0.12 osc3saw=1 osc3tri=0 osc3rng=1 osc3tune=0.1 osc3lvl=6 osc1lvl=8 osc2lvl=8 cut=1200 emph=2.5 contour=5 fd=0.7 fs=5 "
                               "aa=0.003 as=9.5 ar=0.3 glide=0.04 glon=1 vel=35 modwave=2 modspeed=5 oscmod=1" FX_DL(7, 20, 14) FX_RV(1.6, 10) },
        { "LEADS", "Whistle", "osc1saw=0 osc1tri=1 osc1rng=3 osc1lvl=8 osc2lvl=0 noise=1.2 pink=1 mode=2 cut=3000 emph=1 contour=1 aa=0.04 ar=0.35 "
                              "lfo2wave=0 lfo2speed=5.5 m1src=2 m1dst=1 m1amt=0.6 m2src=12 m2dst=1 m2amt=0.8" FX_DL(7, 25, 15) FX_RV(3.0, 25) },
        { "LEADS", "Resonant Pluck", "cut=400 emph=6 contour=7 fa=0.001 fd=0.35 fs=2 fr=0.3 aa=0.001 ad=0.8 as=7 ar=0.3 vel=60 m1src=7 m1dst=12 m1amt=20"
                                     FX_DL(7, 35, 22) FX_RV(2.0, 15) },
        { "LEADS", "Matrix Solo", "osc2saw=0 osc2pul=1 osc2pw=35 osc2tune=0.07 mode=1 cut=1800 emph=3 contour=4 fd=0.6 fs=5 aa=0.004 ar=0.3 "
                                  "lfo2wave=1 lfo2speed=0.3 m1src=2 m1dst=6 m1amt=30 modwave=2 modspeed=5.5 oscmod=1" FX_CH(25) FX_RV(2.4, 15) },
        { "LEADS", "Hollow Lead", "osc1saw=0 osc1pul=1 osc1pw=15 osc2saw=0 osc2tri=1 osc2rng=3 osc2lvl=6 mode=2 cut=2200 emph=2 contour=3 vol=10 "
                                  "modwave=2 modspeed=5 oscmod=1" FX_CH(35) FX_DL(7, 25, 15) FX_RV(2.5, 18) },
        { "LEADS", "Wind Lead", "osc2saw=0 osc2pul=1 osc2pw=40 cut=600 emph=2 contour=2 fa=0.02 aa=0.02 ar=0.2 glide=0.04 glon=1 vel=20 "
                                "m1src=14 m1dst=12 m1amt=60 m2src=12 m2dst=12 m2amt=35 lfo2speed=5.3 m3src=2 m3via=12 m3dst=1 m3amt=2" FX_RV(2.4, 18) },
        { "LEADS", "FM Edge", "osc3saw=0 osc3tri=1 osc3rng=2 osc3tune=7 osc3lvl=0 modwave=0 modamt=3 oscmod=1 cut=3000 emph=2 contour=3 fd=0.5 fs=5 "
                              "m1src=10 m1dst=17 m1amt=50" FX_DL(5, 25, 15) FX_RV(1.8, 12) },
        // ---------------------------------------------------------------- PADS
        { "PADS", "Warm Pad", "osc2saw=0 osc2pul=1 osc2pw=35 osc2tune=0.1 osc2lvl=6 osc3saw=1 osc3tri=0 osc3lvl=3 osc3rng=1 osc3tune=-0.05 cut=900 emph=2 contour=4 "
                              "ktrk=40 fa=1.5 fd=3 fs=4 fr=2.5 aa=0.8 ad=2 as=10 ar=2.5 vel=35 drift=40" FX_CH(45) FX_RV(4.5, 30) },
        { "PADS", "Glass Pad", "osc1saw=0 osc1tri=1 osc1pul=1 osc1pw=20 osc2saw=0 osc2tri=1 osc2tune=5 osc2rng=3 osc1lvl=9 osc2lvl=6 vol=10 mode=11 cut=1300 emph=4 "
                               "contour=3 ktrk=70 fa=0.8 fd=3 fs=5 fr=3 aa=0.6 ad=2 as=9 ar=3 drift=30" FX_CH(40) FX_DL(8, 35, 18) FX_RV(6.0, 38) },
        { "PADS", "Sweep Pad", "osc2tune=-0.12 cut=300 emph=6 contour=6 fa=4 fd=6 fs=2 fr=4 aa=1.5 ad=3 as=10 ar=3.5 vel=25 drift=50 noise=0.5 pink=1"
                               FX_CH(50) FX_RV(5.5, 35) },
        { "PADS", "Analog Choir", "osc1saw=0 osc1pul=1 osc1pw=40 osc2tune=0.1 mode=8 cut=1100 emph=3 contour=1 ktrk=30 aa=1.2 as=10 ar=2.5 "
                                  "lfo2wave=0 lfo2speed=0.2 m1src=2 m1dst=12 m1amt=6" FX_CH(70) FX_RV(6.5, 40) },
        { "PADS", "Dark Matter", "osc2rng=1 osc2tune=-0.1 cut=350 emph=4 contour=5 fa=3 fd=4 fs=3 fr=3 aa=1.5 as=10 ar=3 lfo2wave=6 lfo2speed=0.3 "
                                 "m1src=2 m1dst=12 m1amt=8" FX_CH(40) FX_RV(7.0, 35) },
        { "PADS", "Shimmer Pad", "osc1saw=0 osc1tri=1 osc2saw=0 osc2pul=1 osc2pw=20 osc2rng=3 osc2lvl=6 mode=2 cut=3000 emph=1.5 contour=2 aa=1.0 as=10 ar=3 vol=7.5"
                                 " dlping=1" FX_CH(45) FX_DL(8, 45, 25) FX_RV(7.0, 40) },
        { "PADS", "PWM Pad", "osc1saw=0 osc1pul=1 osc2saw=0 osc2pul=1 osc2tune=0.08 cut=1800 emph=1.5 contour=2 aa=0.7 as=10 ar=2.2 lfo2wave=1 lfo2speed=0.4 "
                             "modwave=2 modspeed=0.27 m1src=2 m1dst=5 m1amt=40 m2src=1 m2dst=6 m2amt=35" FX_CH(45) FX_RV(4.0, 30) },
        { "PADS", "Breathing Pad", "osc2tune=0.09 cut=700 emph=2.5 contour=2 fa=2 fs=5 aa=1.4 as=10 ar=2.8 lfo2wave=0 lfo2speed=0.15 m1src=2 m1dst=12 m1amt=15"
                                   FX_CH(40) FX_RV(5.0, 32) },
        { "PADS", "Wide Pad", "osc2tune=0.11 osc3saw=1 osc3tri=0 osc3lvl=5 osc3tune=-0.07 osc3rng=2 cut=1400 emph=1.5 contour=2 aa=0.9 as=10 ar=2.5 spread=100 "
                              "m1src=21 m1dst=12 m1amt=8 m2src=20 m2dst=1 m2amt=0.3" FX_CH(50) FX_RV(5.0, 32) },
        { "PADS", "Bell Pad", "osc1saw=0 osc1tri=1 osc2saw=0 osc2tri=1 osc2rng=3 osc2tune=7 osc2lvl=5 mode=2 cut=3500 contour=1 aa=0.005 ad=2.5 as=4 ar=2.5 vel=50"
                              FX_CH(35) FX_DL(8, 35, 18) FX_RV(6.0, 38) },
        // ---------------------------------------------------------------- STRINGS
        { "STRINGS", "Matrix Strings", "osc3lvl=0 osc3rng=3 osc3saw=0 osc3tri=1 o3kb=0 o3lo=1 mode=2 cut=2400 emph=1 contour=3 ktrk=50 fa=0.4 fd=1.5 fs=6 fr=0.9 "
                                       "aa=0.35 ad=1 as=9 ar=1.2 oscmod=1 modamt=0.25 vel=30 drift=40" FX_CH(45) FX_RV(3.0, 28) },
        { "STRINGS", "Slow Strings", "osc2pul=1 osc2pw=30 osc2tune=-0.1 osc2lvl=6 osc3lvl=0 osc3rng=3 o3kb=0 o3lo=1 mode=0 cut=1800 emph=0.5 contour=2.5 ktrk=60 "
                                     "fa=1.4 fd=2.5 fs=6 fr=2 aa=1.2 ad=2 as=10 ar=2.2 oscmod=1 modamt=0.2 vel=20 drift=45" FX_CH(50) FX_RV(4.5, 32) },
        { "STRINGS", "Ensemble Strings", "osc2tune=0.12 osc3saw=1 osc3tri=0 osc3rng=2 osc3tune=-0.06 osc3lvl=6 mode=2 cut=3200 emph=0.5 contour=1.5 ktrk=70 "
                                         "fa=0.5 fd=1 fs=8 aa=0.45 ad=1 as=10 ar=1 spread=70 lfo2speed=5.2 m1src=2 m1dst=1 m1amt=0.5"
                                         " fxmodon=1 fxmodtype=0 chrate=0.6 chdepth=70 chdelay=8 chmix=60" FX_RV(3.0, 30) },
        { "STRINGS", "Violins", "osc2tune=0.07 mode=1 cut=2600 emph=1 contour=2 fa=0.25 fd=0.8 fs=6 aa=0.25 as=10 ar=0.6 vel=50 lfo2speed=5.5 "
                                "m1src=7 m1dst=12 m1amt=15 m2src=2 m2dst=1 m2amt=0.6 m3src=12 m3dst=12 m3amt=20 spread=40" FX_CH(40) FX_RV(2.8, 28) },
        { "STRINGS", "Cellos", "osc1rng=1 osc2rng=1 osc2tune=0.08 cut=1200 emph=1 contour=2.5 fa=0.3 fd=1 fs=6 aa=0.3 as=10 ar=0.8 vel=40 lfo2speed=5 "
                               "m1src=2 m1dst=1 m1amt=0.5 m2src=7 m2dst=12 m2amt=12" FX_CH(35) FX_RV(2.8, 25) },
        { "STRINGS", "Pizzicato", "osc2tune=0.06 cut=600 emph=1.5 contour=4 fa=0.001 fd=0.25 fs=0 fr=0.25 aa=0.001 ad=0.35 as=0 ar=0.3 vel=70 "
                                  "m1src=7 m1dst=12 m1amt=20" FX_RV(2.0, 30) },
        { "STRINGS", "Tremolo Strings", "osc2tune=0.1 mode=2 cut=2400 contour=1.5 aa=0.2 as=10 ar=0.8 lfo2wave=0 lfo2speed=7 m1src=2 m1dst=15 m1amt=-35 spread=50"
                                        FX_CH(40) FX_RV(3.0, 28) },
        { "STRINGS", "String Machine", "osc2rng=3 osc2lvl=5 mode=2 cut=4000 emph=0 contour=0 aa=0.3 as=10 ar=1.2"
                                       " fxmodon=1 fxmodtype=0 chrate=0.9 chdepth=90 chdelay=6 chmix=80" FX_RV(3.5, 30) },
        { "STRINGS", "Octave Strings", "osc2rng=1 osc2lvl=6 osc2tune=0.06 mode=2 cut=2200 contour=1.5 fa=0.4 aa=0.4 as=10 ar=1.2 spread=60 lfo2speed=5.2 "
                                       "m1src=2 m1dst=1 m1amt=0.4" FX_CH(50) FX_RV(3.5, 30) },
        { "STRINGS", "Swell Strings", "osc2tune=0.1 cut=1000 contour=3 fa=2.5 fd=2 fs=7 fr=2.5 aa=2.5 as=10 ar=2.5 m1src=16 m1dst=12 m1amt=30 "
                                      "lfo2speed=5 m2src=2 m2dst=1 m2amt=0.4" FX_CH(45) FX_RV(5.0, 35) },
        // ---------------------------------------------------------------- BRASS
        { "BRASS", "Oberheim Brass", "osc2tune=0.1 cut=700 emph=1.5 contour=5.5 fa=0.06 fd=0.5 fs=4.5 fr=0.4 aa=0.02 ad=0.5 as=9 ar=0.35 vel=40 "
                                     "m1src=7 m1dst=14 m1amt=25" FX_CH(25) FX_RV(2.2, 18) },
        { "BRASS", "Jump Brass", "osc2tune=0.12 cut=900 emph=2 contour=6 fa=0.01 fd=0.3 fs=5 fr=0.3 aa=0.005 ad=0.4 as=9 ar=0.3 vel=45 m1src=7 m1dst=12 m1amt=15"
                                 FX_CH(30) FX_RV(1.8, 15) },
        { "BRASS", "Soft Horns", "osc2saw=0 osc2pul=1 osc2pw=40 osc2tune=0.06 cut=500 emph=1 contour=4 fa=0.12 fd=0.8 fs=5 aa=0.08 as=9 ar=0.5 lfo2speed=5 "
                                 "m1src=2 m1via=12 m1dst=1 m1amt=2" FX_CH(30) FX_RV(3.0, 25) },
        { "BRASS", "Trumpet", "osc2tune=0.05 osc2lvl=5 cut=650 emph=2.5 contour=6 fa=0.045 fd=0.25 fs=6.5 fr=0.15 aa=0.03 ad=0.3 as=9 ar=0.15 vel=60 lfo2speed=5.2 "
                              "m1src=7 m1dst=12 m1amt=25 m2src=14 m2dst=12 m2amt=50 m3src=2 m3via=12 m3dst=1 m3amt=2" FX_RV(2.2, 18) },
        { "BRASS", "Trombone", "osc1rng=1 osc2rng=1 osc2tune=0.06 cut=400 emph=2 contour=5.5 fa=0.07 fd=0.4 fs=6 aa=0.05 as=9 ar=0.25 glide=0.06 glon=1 vel=50 "
                               "m1src=7 m1dst=12 m1amt=20 m2src=14 m2dst=12 m2amt=45" FX_RV(2.4, 20) },
        { "BRASS", "French Horn", "osc2saw=0 osc2tri=1 osc2lvl=6 cut=350 emph=1 contour=4 fa=0.1 fd=0.6 fs=5 aa=0.09 as=9 ar=0.4 vel=40 lfo2speed=4.8 "
                                  "m1src=7 m1dst=12 m1amt=15 m2src=2 m2via=12 m2dst=1 m2amt=1.5" FX_RV(3.5, 30) },
        { "BRASS", "Brass Stab", "osc2tune=0.1 cut=800 emph=2 contour=6 fa=0.001 fd=0.25 fs=3 fr=0.2 aa=0.001 ad=0.3 as=6 ar=0.2 vel=50" FX_CH(20) FX_RV(1.6, 15) },
        { "BRASS", "Brass Ensemble", "osc2tune=0.1 osc3saw=1 osc3tri=0 osc3rng=2 osc3tune=-0.1 osc3lvl=6 cut=750 emph=1.5 contour=5 fa=0.05 fd=0.5 fs=5 aa=0.03 as=9 "
                                     "ar=0.35 vel=40 spread=60 m1src=21 m1dst=12 m1amt=8" FX_CH(35) FX_RV(2.5, 20) },
        { "BRASS", "Tuba", "osc1rng=0 osc2rng=1 cut=300 emph=1.5 contour=5 fa=0.08 fd=0.4 fs=5 aa=0.06 as=9 ar=0.3 vel=40" FX_RV(2.0, 15) },
        { "BRASS", "Brecker Rotate Brass", "osc2saw=0 osc2pul=1 osc2pw=38 osc2tune=0.08 cut=800 emph=2 contour=5 fa=0.03 fd=0.5 fs=5 aa=0.01 as=9 ar=0.3 vel=45 "
                                           "glide=0.03 glon=1 m1src=21 m1dst=12 m1amt=15 m2src=20 m2dst=12 m2amt=8 m3src=14 m3dst=12 m3amt=40 spread=80"
                                           FX_CH(30) FX_DL(7, 25, 15) FX_RV(2.5, 20) },
        // ---------------------------------------------------------------- ARPEGGIOS
        { "ARPS", "Arp Classic", "arpon=1 arpmode=0 arpoct=1 arprate=4 arpgate=50 cut=800 emph=4 contour=5 fd=0.25 fs=2 aa=0.001 ad=0.3 as=6 ar=0.2"
                                 FX_DL(7, 30, 20) FX_RV(2.0, 15) },
        { "ARPS", "Arp Bounce", "arpon=1 arpmode=2 arpoct=2 arprate=4 arpgate=45 osc1saw=0 osc1pul=1 osc1pw=30 cut=1500 emph=3 contour=4 fd=0.3 fs=3 aa=0.001 ar=0.2 "
                                "dlping=1" FX_DL(5, 35, 22) FX_RV(2.0, 15) },
        { "ARPS", "Arp Random Bells", "arpon=1 arpmode=3 arpoct=2 arprate=4 arpgate=40 osc1saw=0 osc1tri=1 osc2saw=0 osc2tri=1 osc2rng=3 osc2tune=7 osc2lvl=4 mode=2 "
                                      "cut=4000 contour=1 aa=0.001 ad=0.6 as=0 ar=0.6 vel=50" FX_DL(7, 35, 20) FX_RV(4.0, 35) },
        { "ARPS", "Arp Chord Stab", "arpon=1 arpmode=5 arpoct=0 arprate=2 arpgate=30 osc2tune=0.1 cut=900 emph=2 contour=6 fa=0.001 fd=0.25 fs=3 aa=0.001 ad=0.3 as=6 "
                                    "ar=0.2 vel=40" FX_DL(7, 30, 20) FX_RV(2.0, 18) },
        { "ARPS", "Arp Triplet Pluck", "arpon=1 arpmode=0 arpoct=1 arprate=5 arpgate=50 cut=500 emph=5 contour=6 fa=0.001 fd=0.2 fs=0 fr=0.2 aa=0.001 ad=0.4 as=0 ar=0.3 "
                                       "vel=60 m1src=7 m1dst=12 m1amt=20" FX_DL(6, 35, 20) FX_RV(2.5, 20) },
        { "ARPS", "Arp Swing Bass", "arpon=1 arpmode=1 arpoct=0 arprate=4 arpgate=55 arpswing=40 osc1rng=1 osc2rng=1 osc2tune=0.06 cut=500 emph=5 contour=6 fd=0.25 "
                                    "fs=1 aa=0.001 ad=0.3 as=7 ar=0.15 vel=50" FX_RV(1.2, 10) },
        { "ARPS", "Arp Sync Sweep", "arpon=1 arpmode=0 arpoct=1 arprate=4 arpgate=60 osc1lvl=3 osc2lvl=9 sync=1 osc2tune=3 cut=3000 emph=2 contour=3 fd=0.3 fs=4 "
                                    "aa=0.001 ad=0.3 as=7 ar=0.2 lfo2wave=1 lfo2speed=0.2 m1src=2 m1dst=3 m1amt=25" FX_DL(7, 30, 20) FX_RV(2.0, 15) },
        { "ARPS", "Arp Filter Dance", "arpon=1 arpmode=2 arpoct=0 arprate=6 arpgate=70 cut=900 emph=6 contour=3 fd=0.2 fs=3 aa=0.001 as=8 ar=0.1 lfo2wave=0 "
                                      "lfo2speed=0.25 m1src=2 m1dst=12 m1amt=30" FX_DL(5, 30, 18) FX_RV(2.0, 15) },
        { "ARPS", "Arp As Played", "arpon=1 arpmode=4 arpoct=0 arprate=2 arpgate=80 osc2saw=0 osc2pul=1 osc2pw=35 osc2tune=0.08 cut=1200 emph=2 contour=3 fd=0.6 fs=3 "
                                   "aa=0.005 ad=0.8 as=5 ar=0.8" FX_CH(40) FX_DL(8, 35, 20) FX_RV(5.0, 35) },
        { "ARPS", "Arp Octave Pulse", "arpon=1 arpmode=0 arpoct=3 arprate=4 arpgate=40 osc1saw=0 osc1pul=1 osc1pw=12 osc2saw=0 osc2pul=1 osc2pw=20 osc2tune=0.08 "
                                      "cut=2200 emph=2 contour=3 fd=0.25 fs=3 aa=0.001 ad=0.3 as=5 ar=0.2" FX_CH(35) FX_DL(7, 35, 20) FX_RV(2.5, 20) },
    };
    return p;
}

#undef FX_CH
#undef FX_DL
#undef FX_RV
} // namespace obpresets
