/* VM NFSW v1.0.0 — Venomeum · NEED FOR SWEEP · NonStop VM Scanner (native)
 * Educational scanner for unsolved Bitcoin Puzzle ranges + seed candidates. CPU only, no deps.
 * Acquired as Venomeum's own 2026-12-11, reborn as VM NFSW v1.0.0.
 * Lineage: NFSW GhostBird v1.2.1 -> v1.3.0 seed mode -> VM NFSW v1.0.0.
 * Seed mode (--seed): random 12-word BIP39 candidates derived WITHOUT checksum
 * validation (checksum-invalid phrases kept — Genesis Block / Movie Enigma lesson),
 * PBKDF2-HMAC-SHA512 under salts "mnemonic" / "mnemonicSatoshi Nakamoto" at
 * 2048/181505/200913 rounds, privkey = seed[0:32]. SHA-512/HMAC/PBKDF2 + BIP39
 * wordlist embedded, no deps.
 * On a hit: save key + WIF + wallet backup files, verify, then STOP.
 * The outer supervisor (run-nfsw.sh) does not restart after a hit.
 * Build (portable, shipped): gcc -O3 -pthread -o nfsw nfsw.c   (add -march=native only for your own machine)
 * Run:   ./nfsw targets.txt [threads] [watchdog_sec]   |  ./nfsw --seed targets.txt [threads] [watchdog_sec]
 *        ./nfsw --selftest  |  ./nfsw --hash <privkey_hex>  |  ./nfsw --test-hit
 * targets.txt lines: puzzle#,address   (or puzzle#,hash160hex40)
 * Venomeum (c) 2026 · ✌ - $VMH · https://venomeum.github.io/
 * Credits: multi-ai-agent · dra69on · aoxy · agnarez · 0xindy · 0xfinu · zync · claude.ai research */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <pthread.h>
#include <unistd.h>
#include <signal.h>
#include <time.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <fcntl.h>
#ifdef __linux__
#include <sys/prctl.h>
#endif
typedef uint64_t u64; typedef uint32_t u32; typedef uint8_t u8; typedef unsigned __int128 u128;
#define VER "1.0.0"
#define BATCH 1024
#define MAXT 256
/* ---------- field arithmetic mod p = 2^256 - 2^32 - 977 ---------- */
static const u64 CC=0x1000003D1ULL, P0=0xFFFFFFFEFFFFFC2FULL;
static inline int ge_p(const u64*a){return a[3]==~0ULL&&a[2]==~0ULL&&a[1]==~0ULL&&a[0]>=P0;}
static inline void add_c(u64*a){u128 x=(u128)a[0]+CC;a[0]=(u64)x;u64 c=x>>64;for(int i=1;i<4;i++){x=(u128)a[i]+c;a[i]=(u64)x;c=x>>64;}}
static inline void sub_c(u64*a){u128 x=(u128)a[0]-CC;a[0]=(u64)x;u64 b=(x>>64)&1;for(int i=1;i<4;i++){x=(u128)a[i]-b;a[i]=(u64)x;b=(x>>64)&1;}}
static inline void fe_add(u64*r,const u64*a,const u64*b){u128 x;u64 c=0;for(int i=0;i<4;i++){x=(u128)a[i]+b[i]+c;r[i]=(u64)x;c=x>>64;}if(c||ge_p(r))add_c(r);}
static inline void fe_sub(u64*r,const u64*a,const u64*b){u64 br=0;for(int i=0;i<4;i++){u128 x=(u128)a[i]-b[i]-br;r[i]=(u64)x;br=(x>>64)&1;}if(br)sub_c(r);}
static void fe_mul(u64*r,const u64*a,const u64*b){
  u64 t[8]={0};
  for(int i=0;i<4;i++){u64 c=0;for(int j=0;j<4;j++){u128 x=(u128)a[i]*b[j]+t[i+j]+c;t[i+j]=(u64)x;c=x>>64;}t[i+4]=c;}
  u64 s[5];u128 c=0;
  for(int i=0;i<4;i++){u128 x=(u128)t[4+i]*CC+t[i]+c;s[i]=(u64)x;c=x>>64;}
  s[4]=(u64)c;
  u128 x=(u128)s[4]*CC+s[0];r[0]=(u64)x;c=x>>64;
  for(int i=1;i<4;i++){x=(u128)s[i]+c;r[i]=(u64)x;c=x>>64;}
  if(c)add_c(r);
  if(ge_p(r))add_c(r);
}
static void fe_inv(u64*r,const u64*a){
  static const u64 E[4]={0xFFFFFFFEFFFFFC2DULL,~0ULL,~0ULL,~0ULL};
  u64 res[4]={1,0,0,0},b[4];memcpy(b,a,32);
  for(int i=0;i<256;i++){if((E[i>>6]>>(i&63))&1)fe_mul(res,res,b);fe_mul(b,b,b);}
  memcpy(r,res,32);
}
/* ---------- curve (Jacobian) ---------- */
static const u64 GX[4]={0x59F2815B16F81798ULL,0x029BFCDB2DCE28D9ULL,0x55A06295CE870B07ULL,0x79BE667EF9DCBBACULL};
static const u64 GY[4]={0x9C47D08FFB10D4B8ULL,0xFD17B448A6855419ULL,0x5DA4FBFC0E1108A8ULL,0x483ADA7726A3C465ULL};
typedef struct{u64 x[4],y[4],z[4];}pt;
#define M(r,a,b) fe_mul(r,a,b)
static void pdbl(pt*p){
  u64 A[4],B[4],C[4],D[4],E[4],F[4],t[4];
  M(A,p->x,p->x);M(B,p->y,p->y);M(C,B,B);
  fe_add(t,p->x,B);M(t,t,t);fe_sub(t,t,A);fe_sub(t,t,C);fe_add(D,t,t);
  fe_add(E,A,A);fe_add(E,E,A);M(F,E,E);
  u64 X3[4],Y3[4],Z3[4];fe_add(t,D,D);fe_sub(X3,F,t);
  fe_sub(t,D,X3);M(Y3,E,t);fe_add(C,C,C);fe_add(C,C,C);fe_add(C,C,C);fe_sub(Y3,Y3,C);
  M(Z3,p->y,p->z);fe_add(Z3,Z3,Z3);
  memcpy(p->x,X3,32);memcpy(p->y,Y3,32);memcpy(p->z,Z3,32);
}
static void padd_g(pt*p){ /* p += G (mixed) */
  u64 ZZ[4],H[4],HH[4],I[4],J[4],r[4],V[4],t[4],X3[4],Y3[4],Z3[4];
  M(ZZ,p->z,p->z);M(t,GX,ZZ);fe_sub(H,t,p->x);M(HH,H,H);
  fe_add(I,HH,HH);fe_add(I,I,I);M(J,H,I);
  M(t,GY,p->z);M(t,t,ZZ);fe_sub(t,t,p->y);fe_add(r,t,t);
  M(V,p->x,I);
  M(X3,r,r);fe_sub(X3,X3,J);fe_sub(X3,X3,V);fe_sub(X3,X3,V);
  fe_sub(t,V,X3);M(Y3,r,t);M(t,p->y,J);fe_add(t,t,t);fe_sub(Y3,Y3,t);
  fe_add(t,p->z,H);M(Z3,t,t);fe_sub(Z3,Z3,ZZ);fe_sub(Z3,Z3,HH);
  memcpy(p->x,X3,32);memcpy(p->y,Y3,32);memcpy(p->z,Z3,32);
}
static void pmul(pt*r,const u64*k){
  int top=255;while(top>=0&&!((k[top>>6]>>(top&63))&1))top--;
  memcpy(r->x,GX,32);memcpy(r->y,GY,32);r->z[0]=1;r->z[1]=r->z[2]=r->z[3]=0;
  for(int i=top-1;i>=0;i--){pdbl(r);if((k[i>>6]>>(i&63))&1)padd_g(r);}
}
/* ---------- SHA256 / RIPEMD160 ---------- */
static const u32 KS[64]={0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
static const u32 SIV[8]={0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
#define ROR(x,n) (((x)>>(n))|((x)<<(32-(n))))
#define ROL(x,n) (((x)<<(n))|((x)>>(32-(n))))
static void sha_c(u32*h,const u8*b){
  u32 w[64];for(int i=0;i<16;i++)w[i]=__builtin_bswap32(((const u32*)b)[i]);
  for(int i=16;i<64;i++){u32 a=w[i-15],c=w[i-2];w[i]=w[i-16]+(ROR(a,7)^ROR(a,18)^(a>>3))+w[i-7]+(ROR(c,17)^ROR(c,19)^(c>>10));}
  u32 a=h[0],bb=h[1],c=h[2],d=h[3],e=h[4],f=h[5],g=h[6],hh=h[7];
  for(int i=0;i<64;i++){u32 t1=hh+(ROR(e,6)^ROR(e,11)^ROR(e,25))+((e&f)^(~e&g))+KS[i]+w[i],t2=(ROR(a,2)^ROR(a,13)^ROR(a,22))+((a&bb)^(a&c)^(bb&c));hh=g;g=f;f=e;e=d+t1;d=c;c=bb;bb=a;a=t1+t2;}
  h[0]+=a;h[1]+=bb;h[2]+=c;h[3]+=d;h[4]+=e;h[5]+=f;h[6]+=g;h[7]+=hh;
}
static void sha256(const u8*m,size_t n,u8*out){
  u32 h[8];memcpy(h,SIV,32);u8 blk[128]={0};size_t i=0;
  for(;i+64<=n;i+=64)sha_c(h,m+i);
  size_t r=n-i;memcpy(blk,m+i,r);blk[r]=0x80;size_t L=(r<56)?64:128;
  u64 bits=(u64)n*8;for(int j=0;j<8;j++)blk[L-1-j]=bits>>(8*j);
  sha_c(h,blk);if(L==128)sha_c(h,blk+64);
  for(int j=0;j<8;j++){u32 v=__builtin_bswap32(h[j]);memcpy(out+4*j,&v,4);}
}
/* ---------- SHA512 / HMAC-SHA512 / PBKDF2 (v1.3.0, seed mode) ---------- */
static const u64 K512[80]={
0x428a2f98d728ae22ULL,0x7137449123ef65cdULL,0xb5c0fbcfec4d3b2fULL,0xe9b5dba58189dbbcULL,0x3956c25bf348b538ULL,0x59f111f1b605d019ULL,0x923f82a4af194f9bULL,0xab1c5ed5da6d8118ULL,
0xd807aa98a3030242ULL,0x12835b0145706fbeULL,0x243185be4ee4b28cULL,0x550c7dc3d5ffb4e2ULL,0x72be5d74f27b896fULL,0x80deb1fe3b1696b1ULL,0x9bdc06a725c71235ULL,0xc19bf174cf692694ULL,
0xe49b69c19ef14ad2ULL,0xefbe4786384f25e3ULL,0x0fc19dc68b8cd5b5ULL,0x240ca1cc77ac9c65ULL,0x2de92c6f592b0275ULL,0x4a7484aa6ea6e483ULL,0x5cb0a9dcbd41fbd4ULL,0x76f988da831153b5ULL,
0x983e5152ee66dfabULL,0xa831c66d2db43210ULL,0xb00327c898fb213fULL,0xbf597fc7beef0ee4ULL,0xc6e00bf33da88fc2ULL,0xd5a79147930aa725ULL,0x06ca6351e003826fULL,0x142929670a0e6e70ULL,
0x27b70a8546d22ffcULL,0x2e1b21385c26c926ULL,0x4d2c6dfc5ac42aedULL,0x53380d139d95b3dfULL,0x650a73548baf63deULL,0x766a0abb3c77b2a8ULL,0x81c2c92e47edaee6ULL,0x92722c851482353bULL,
0xa2bfe8a14cf10364ULL,0xa81a664bbc423001ULL,0xc24b8b70d0f89791ULL,0xc76c51a30654be30ULL,0xd192e819d6ef5218ULL,0xd69906245565a910ULL,0xf40e35855771202aULL,0x106aa07032bbd1b8ULL,
0x19a4c116b8d2d0c8ULL,0x1e376c085141ab53ULL,0x2748774cdf8eeb99ULL,0x34b0bcb5e19b48a8ULL,0x391c0cb3c5c95a63ULL,0x4ed8aa4ae3418acbULL,0x5b9cca4f7763e373ULL,0x682e6ff3d6b2b8a3ULL,
0x748f82ee5defb2fcULL,0x78a5636f43172f60ULL,0x84c87814a1f0ab72ULL,0x8cc702081a6439ecULL,0x90befffa23631e28ULL,0xa4506cebde82bde9ULL,0xbef9a3f7b2c67915ULL,0xc67178f2e372532bULL,
0xca273eceea26619cULL,0xd186b8c721c0c207ULL,0xeada7dd6cde0eb1eULL,0xf57d4f7fee6ed178ULL,0x06f067aa72176fbaULL,0x0a637dc5a2c898a6ULL,0x113f9804bef90daeULL,0x1b710b35131c471bULL,
0x28db77f523047d84ULL,0x32caab7b40c72493ULL,0x3c9ebe0a15c9bebcULL,0x431d67c49c100d4cULL,0x4cc5d4becb3e42b6ULL,0x597f299cfc657e2aULL,0x5fcb6fab3ad6faecULL,0x6c44198c4a475817ULL};
static const u64 SIV512[8]={0x6a09e667f3bcc908ULL,0xbb67ae8584caa73bULL,0x3c6ef372fe94f82bULL,0xa54ff53a5f1d36f1ULL,0x510e527fade682d1ULL,0x9b05688c2b3e6c1fULL,0x1f83d9abfb41bd6bULL,0x5be0cd19137e2179ULL};
#define ROR64(x,n) (((x)>>(n))|((x)<<(64-(n))))
static void sha512_c(u64*h,const u8*b){
  u64 w[80];for(int i=0;i<16;i++)w[i]=__builtin_bswap64(((const u64*)b)[i]);
  for(int i=16;i<80;i++){u64 a=w[i-15],c=w[i-2];w[i]=w[i-16]+(ROR64(a,1)^ROR64(a,8)^(a>>7))+w[i-7]+(ROR64(c,19)^ROR64(c,61)^(c>>6));}
  u64 a=h[0],bb=h[1],c=h[2],d=h[3],e=h[4],f=h[5],g=h[6],hh=h[7];
  for(int i=0;i<80;i++){u64 t1=hh+(ROR64(e,14)^ROR64(e,18)^ROR64(e,41))+((e&f)^(~e&g))+K512[i]+w[i],t2=(ROR64(a,28)^ROR64(a,34)^ROR64(a,39))+((a&bb)^(a&c)^(bb&c));hh=g;g=f;f=e;e=d+t1;d=c;c=bb;bb=a;a=t1+t2;}
  h[0]+=a;h[1]+=bb;h[2]+=c;h[3]+=d;h[4]+=e;h[5]+=f;h[6]+=g;h[7]+=hh;
}
/* SHA-512 with optional pre-absorbed prefix state: h0 = state after plen bytes
 * (plen must be a multiple of 128), or NULL for a fresh hash. */
static void sha512x(const u64*h0,size_t plen,const u8*m,size_t n,u8*out){
  u64 h[8];if(h0)memcpy(h,h0,64);else memcpy(h,SIV512,64);
  u8 blk[256]={0};size_t i=0;
  for(;i+128<=n;i+=128)sha512_c(h,m+i);
  size_t r=n-i;memcpy(blk,m+i,r);blk[r]=0x80;size_t L=(r<112)?128:256;
  unsigned __int128 bits=(unsigned __int128)(plen+n)*8;
  for(int j=0;j<16;j++)blk[L-1-j]=(u8)(bits>>(8*j));
  sha512_c(h,blk);if(L==256)sha512_c(h,blk+128);
  for(int j=0;j<8;j++){u64 v=__builtin_bswap64(h[j]);memcpy(out+8*j,&v,8);}
}
static void sha512(const u8*m,size_t n,u8*out){sha512x(0,0,m,n,out);}
/* HMAC-SHA512 with precomputed inner/outer pad states (key absorbed once). */
typedef struct{u64 ih[8],oh[8];}hmac512_ctx;
static void hmac512_init(hmac512_ctx*c,const u8*key,size_t klen){
  u8 k[128]={0};
  if(klen>128)sha512(key,klen,k);else memcpy(k,key,klen);
  u8 blk[128];
  for(int i=0;i<128;i++)blk[i]=k[i]^0x36;
  memcpy(c->ih,SIV512,64);sha512_c(c->ih,blk);
  for(int i=0;i<128;i++)blk[i]=k[i]^0x5c;
  memcpy(c->oh,SIV512,64);sha512_c(c->oh,blk);
}
static void hmac512(const hmac512_ctx*c,const u8*m,size_t n,u8*out){
  u8 inner[64];sha512x(c->ih,128,m,n,inner);sha512x(c->oh,128,inner,64,out);
}
/* PBKDF2-HMAC-SHA512, 64-byte output (single block, index 1). */
static void pbkdf2_sha512(const u8*pw,size_t pwlen,const u8*salt,size_t slen,u32 rounds,u8*out){
  hmac512_ctx c;hmac512_init(&c,pw,pwlen);
  u8 msg[256];memcpy(msg,salt,slen);msg[slen]=0;msg[slen+1]=0;msg[slen+2]=0;msg[slen+3]=1;
  u8 u[64],t[64];hmac512(&c,msg,slen+4,u);memcpy(t,u,64);
  for(u32 i=1;i<rounds;i++){hmac512(&c,u,64,u);for(int j=0;j<64;j++)t[j]^=u[j];}
  memcpy(out,t,64);
}
/* BIP39 English wordlist (2048 words, abandon..zoo), packed space-separated.
 * Source: https://raw.githubusercontent.com/bitcoin/bips/master/bip-0039/english.txt */
static const char BIP39_WORDS[]=
"abandon ability able about above absent absorb abstract absurd abuse access accident account accuse achieve "
"acid acoustic acquire across act action actor actress actual adapt add addict address adjust admit adult "
"advance advice aerobic affair afford afraid again age agent agree ahead aim air airport aisle alarm album "
"alcohol alert alien all alley allow almost alone alpha already also alter always amateur amazing among amount "
"amused analyst anchor ancient anger angle angry animal ankle announce annual another answer antenna antique "
"anxiety any apart apology appear apple approve april arch arctic area arena argue arm armed armor army around "
"arrange arrest arrive arrow art artefact artist artwork ask aspect assault asset assist assume asthma athlete "
"atom attack attend attitude attract auction audit august aunt author auto autumn average avocado avoid awake "
"aware away awesome awful awkward axis baby bachelor bacon badge bag balance balcony ball bamboo banana banner "
"bar barely bargain barrel base basic basket battle beach bean beauty because become beef before begin behave "
"behind believe below belt bench benefit best betray better between beyond bicycle bid bike bind biology bird "
"birth bitter black blade blame blanket blast bleak bless blind blood blossom blouse blue blur blush board "
"boat body boil bomb bone bonus book boost border boring borrow boss bottom bounce box boy bracket brain brand "
"brass brave bread breeze brick bridge brief bright bring brisk broccoli broken bronze broom brother brown "
"brush bubble buddy budget buffalo build bulb bulk bullet bundle bunker burden burger burst bus business busy "
"butter buyer buzz cabbage cabin cable cactus cage cake call calm camera camp can canal cancel candy cannon "
"canoe canvas canyon capable capital captain car carbon card cargo carpet carry cart case cash casino castle "
"casual cat catalog catch category cattle caught cause caution cave ceiling celery cement census century "
"cereal certain chair chalk champion change chaos chapter charge chase chat cheap check cheese chef cherry "
"chest chicken chief child chimney choice choose chronic chuckle chunk churn cigar cinnamon circle citizen "
"city civil claim clap clarify claw clay clean clerk clever click client cliff climb clinic clip clock clog "
"close cloth cloud clown club clump cluster clutch coach coast coconut code coffee coil coin collect color "
"column combine come comfort comic common company concert conduct confirm congress connect consider control "
"convince cook cool copper copy coral core corn correct cost cotton couch country couple course cousin cover "
"coyote crack cradle craft cram crane crash crater crawl crazy cream credit creek crew cricket crime crisp "
"critic crop cross crouch crowd crucial cruel cruise crumble crunch crush cry crystal cube culture cup "
"cupboard curious current curtain curve cushion custom cute cycle dad damage damp dance danger daring dash "
"daughter dawn day deal debate debris decade december decide decline decorate decrease deer defense define "
"defy degree delay deliver demand demise denial dentist deny depart depend deposit depth deputy derive "
"describe desert design desk despair destroy detail detect develop device devote diagram dial diamond diary "
"dice diesel diet differ digital dignity dilemma dinner dinosaur direct dirt disagree discover disease dish "
"dismiss disorder display distance divert divide divorce dizzy doctor document dog doll dolphin domain donate "
"donkey donor door dose double dove draft dragon drama drastic draw dream dress drift drill drink drip drive "
"drop drum dry duck dumb dune during dust dutch duty dwarf dynamic eager eagle early earn earth easily east "
"easy echo ecology economy edge edit educate effort egg eight either elbow elder electric elegant element "
"elephant elevator elite else embark embody embrace emerge emotion employ empower empty enable enact end "
"endless endorse enemy energy enforce engage engine enhance enjoy enlist enough enrich enroll ensure enter "
"entire entry envelope episode equal equip era erase erode erosion error erupt escape essay essence estate "
"eternal ethics evidence evil evoke evolve exact example excess exchange excite exclude excuse execute "
"exercise exhaust exhibit exile exist exit exotic expand expect expire explain expose express extend extra eye "
"eyebrow fabric face faculty fade faint faith fall false fame family famous fan fancy fantasy farm fashion fat "
"fatal father fatigue fault favorite feature february federal fee feed feel female fence festival fetch fever "
"few fiber fiction field figure file film filter final find fine finger finish fire firm first fiscal fish fit "
"fitness fix flag flame flash flat flavor flee flight flip float flock floor flower fluid flush fly foam focus "
"fog foil fold follow food foot force forest forget fork fortune forum forward fossil foster found fox fragile "
"frame frequent fresh friend fringe frog front frost frown frozen fruit fuel fun funny furnace fury future "
"gadget gain galaxy gallery game gap garage garbage garden garlic garment gas gasp gate gather gauge gaze "
"general genius genre gentle genuine gesture ghost giant gift giggle ginger giraffe girl give glad glance "
"glare glass glide glimpse globe gloom glory glove glow glue goat goddess gold good goose gorilla gospel "
"gossip govern gown grab grace grain grant grape grass gravity great green grid grief grit grocery group grow "
"grunt guard guess guide guilt guitar gun gym habit hair half hammer hamster hand happy harbor hard harsh "
"harvest hat have hawk hazard head health heart heavy hedgehog height hello helmet help hen hero hidden high "
"hill hint hip hire history hobby hockey hold hole holiday hollow home honey hood hope horn horror horse "
"hospital host hotel hour hover hub huge human humble humor hundred hungry hunt hurdle hurry hurt husband "
"hybrid ice icon idea identify idle ignore ill illegal illness image imitate immense immune impact impose "
"improve impulse inch include income increase index indicate indoor industry infant inflict inform inhale "
"inherit initial inject injury inmate inner innocent input inquiry insane insect inside inspire install intact "
"interest into invest invite involve iron island isolate issue item ivory jacket jaguar jar jazz jealous jeans "
"jelly jewel job join joke journey joy judge juice jump jungle junior junk just kangaroo keen keep ketchup key "
"kick kid kidney kind kingdom kiss kit kitchen kite kitten kiwi knee knife knock know lab label labor ladder "
"lady lake lamp language laptop large later latin laugh laundry lava law lawn lawsuit layer lazy leader leaf "
"learn leave lecture left leg legal legend leisure lemon lend length lens leopard lesson letter level liar "
"liberty library license life lift light like limb limit link lion liquid list little live lizard load loan "
"lobster local lock logic lonely long loop lottery loud lounge love loyal lucky luggage lumber lunar lunch "
"luxury lyrics machine mad magic magnet maid mail main major make mammal man manage mandate mango mansion "
"manual maple marble march margin marine market marriage mask mass master match material math matrix matter "
"maximum maze meadow mean measure meat mechanic medal media melody melt member memory mention menu mercy merge "
"merit merry mesh message metal method middle midnight milk million mimic mind minimum minor minute miracle "
"mirror misery miss mistake mix mixed mixture mobile model modify mom moment monitor monkey monster month moon "
"moral more morning mosquito mother motion motor mountain mouse move movie much muffin mule multiply muscle "
"museum mushroom music must mutual myself mystery myth naive name napkin narrow nasty nation nature near neck "
"need negative neglect neither nephew nerve nest net network neutral never news next nice night noble noise "
"nominee noodle normal north nose notable note nothing notice novel now nuclear number nurse nut oak obey "
"object oblige obscure observe obtain obvious occur ocean october odor off offer office often oil okay old "
"olive olympic omit once one onion online only open opera opinion oppose option orange orbit orchard order "
"ordinary organ orient original orphan ostrich other outdoor outer output outside oval oven over own owner "
"oxygen oyster ozone pact paddle page pair palace palm panda panel panic panther paper parade parent park "
"parrot party pass patch path patient patrol pattern pause pave payment peace peanut pear peasant pelican pen "
"penalty pencil people pepper perfect permit person pet phone photo phrase physical piano picnic picture piece "
"pig pigeon pill pilot pink pioneer pipe pistol pitch pizza place planet plastic plate play please pledge "
"pluck plug plunge poem poet point polar pole police pond pony pool popular portion position possible post "
"potato pottery poverty powder power practice praise predict prefer prepare present pretty prevent price pride "
"primary print priority prison private prize problem process produce profit program project promote proof "
"property prosper protect proud provide public pudding pull pulp pulse pumpkin punch pupil puppy purchase "
"purity purpose purse push put puzzle pyramid quality quantum quarter question quick quit quiz quote rabbit "
"raccoon race rack radar radio rail rain raise rally ramp ranch random range rapid rare rate rather raven raw "
"razor ready real reason rebel rebuild recall receive recipe record recycle reduce reflect reform refuse "
"region regret regular reject relax release relief rely remain remember remind remove render renew rent reopen "
"repair repeat replace report require rescue resemble resist resource response result retire retreat return "
"reunion reveal review reward rhythm rib ribbon rice rich ride ridge rifle right rigid ring riot ripple risk "
"ritual rival river road roast robot robust rocket romance roof rookie room rose rotate rough round route "
"royal rubber rude rug rule run runway rural sad saddle sadness safe sail salad salmon salon salt salute same "
"sample sand satisfy satoshi sauce sausage save say scale scan scare scatter scene scheme school science "
"scissors scorpion scout scrap screen script scrub sea search season seat second secret section security seed "
"seek segment select sell seminar senior sense sentence series service session settle setup seven shadow shaft "
"shallow share shed shell sheriff shield shift shine ship shiver shock shoe shoot shop short shoulder shove "
"shrimp shrug shuffle shy sibling sick side siege sight sign silent silk silly silver similar simple since "
"sing siren sister situate six size skate sketch ski skill skin skirt skull slab slam sleep slender slice "
"slide slight slim slogan slot slow slush small smart smile smoke smooth snack snake snap sniff snow soap "
"soccer social sock soda soft solar soldier solid solution solve someone song soon sorry sort soul sound soup "
"source south space spare spatial spawn speak special speed spell spend sphere spice spider spike spin spirit "
"split spoil sponsor spoon sport spot spray spread spring spy square squeeze squirrel stable stadium staff "
"stage stairs stamp stand start state stay steak steel stem step stereo stick still sting stock stomach stone "
"stool story stove strategy street strike strong struggle student stuff stumble style subject submit subway "
"success such sudden suffer sugar suggest suit summer sun sunny sunset super supply supreme sure surface surge "
"surprise surround survey suspect sustain swallow swamp swap swarm swear sweet swift swim swing switch sword "
"symbol symptom syrup system table tackle tag tail talent talk tank tape target task taste tattoo taxi teach "
"team tell ten tenant tennis tent term test text thank that theme then theory there they thing this thought "
"three thrive throw thumb thunder ticket tide tiger tilt timber time tiny tip tired tissue title toast tobacco "
"today toddler toe together toilet token tomato tomorrow tone tongue tonight tool tooth top topic topple torch "
"tornado tortoise toss total tourist toward tower town toy track trade traffic tragic train transfer trap "
"trash travel tray treat tree trend trial tribe trick trigger trim trip trophy trouble truck true truly "
"trumpet trust truth try tube tuition tumble tuna tunnel turkey turn turtle twelve twenty twice twin twist two "
"type typical ugly umbrella unable unaware uncle uncover under undo unfair unfold unhappy uniform unique unit "
"universe unknown unlock until unusual unveil update upgrade uphold upon upper upset urban urge usage use used "
"useful useless usual utility vacant vacuum vague valid valley valve van vanish vapor various vast vault "
"vehicle velvet vendor venture venue verb verify version very vessel veteran viable vibrant vicious victory "
"video view village vintage violin virtual virus visa visit visual vital vivid vocal voice void volcano volume "
"vote voyage wage wagon wait walk wall walnut want warfare warm warrior wash wasp waste water wave way wealth "
"weapon wear weasel weather web wedding weekend weird welcome west wet whale what wheat wheel when where whip "
"whisper wide width wife wild will win window wine wing wink winner winter wire wisdom wise wish witness wolf "
"woman wonder wood wool word work world worry worth wrap wreck wrestle wrist write wrong yard year yellow you "
"young youth zebra zero zone zoo";
static const u8 RL[80]={0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,7,4,13,1,10,6,15,3,12,0,9,5,2,14,11,8,3,10,14,4,9,15,8,1,2,7,0,6,13,11,5,12,1,9,11,10,0,8,12,4,13,3,7,15,14,5,6,2,4,0,5,9,7,12,2,10,14,1,3,8,11,6,15,13};
static const u8 RR[80]={5,14,7,0,9,2,11,4,13,6,15,8,1,10,3,12,6,11,3,7,0,13,5,10,14,15,8,12,4,9,1,2,15,5,1,3,7,14,6,9,11,8,12,2,10,0,4,13,8,6,4,1,3,11,15,0,5,12,2,13,9,7,10,14,12,15,10,4,1,5,8,7,6,2,13,14,0,3,9,11};
static const u8 SL[80]={11,14,15,12,5,8,7,9,11,13,14,15,6,7,9,8,7,6,8,13,11,9,7,15,7,12,15,9,11,7,13,12,11,13,6,7,14,9,13,15,14,8,13,6,5,12,7,5,11,12,14,15,14,15,9,8,9,14,5,6,8,6,5,12,9,15,5,11,6,8,13,12,5,12,13,14,11,8,5,6};
static const u8 SR[80]={8,9,9,11,13,15,15,5,7,7,8,11,14,14,12,6,9,13,15,7,12,8,9,11,7,7,12,7,6,15,13,11,9,7,15,11,8,6,6,14,12,13,5,14,13,13,7,5,15,5,8,11,14,14,6,14,6,9,12,9,12,5,15,8,8,5,12,9,12,5,14,6,8,13,6,5,15,13,11,11};
static const u32 KL[5]={0,0x5A827999,0x6ED9EBA1,0x8F1BBCDC,0xA953FD4E},KR[5]={0x50A28BE6,0x5C4DD124,0x6D703EF3,0x7A6D76E9,0};
static inline u32 F5(int q,u32 x,u32 y,u32 z){switch(q){case 0:return x^y^z;case 1:return(x&y)|(~x&z);case 2:return(x|~y)^z;case 3:return(x&z)|(y&~z);default:return x^(y|~z);}}
static void rmd_blk(const u32*X,u32*o){ /* single block, standard IV, output 5 LE words */
  u32 a=0x67452301,b=0xefcdab89,c=0x98badcfe,d=0x10325476,e=0xc3d2e1f0,A=a,B=b,C=c,D=d,E=e,T;
  for(int j=0;j<80;j++){int q=j>>4;
    T=ROL(a+F5(q,b,c,d)+X[RL[j]]+KL[q],SL[j])+e;a=e;e=d;d=ROL(c,10);c=b;b=T;
    T=ROL(A+F5(4-q,B,C,D)+X[RR[j]]+KR[q],SR[j])+E;A=E;E=D;D=ROL(C,10);C=B;B=T;}
  T=0xefcdab89u + c + D;o[1]=0x98badcfeu + d + E;o[2]=0x10325476u + e + A;o[3]=0xc3d2e1f0u + a + B;o[4]=0x67452301u + b + C;o[0]=T;
}
static inline void h160(const u64*x,int odd,u32*out){
  u8 blk[64]={0};blk[0]=2|odd;
  for(int i=0;i<4;i++){u64 w=x[3-i];for(int j=0;j<8;j++)blk[1+8*i+j]=(u8)(w>>(56-8*j));}
  blk[33]=0x80;blk[62]=1;blk[63]=8;
  u32 h[8];memcpy(h,SIV,32);sha_c(h,blk);
  u32 X[16]={0};for(int i=0;i<8;i++)X[i]=__builtin_bswap32(h[i]);X[8]=0x80;X[14]=256;
  rmd_blk(X,out);
}
/* ---------- batch: hashes of (k+i)*G, i<BATCH ---------- */
static void batch_hash(const u64*k,u32 (*out)[5]){
  static __thread pt pts[BATCH];static __thread u64 acc[BATCH][4];
  pt p;pmul(&p,k);
  for(int i=0;i<BATCH;i++){pts[i]=p;if(i)M(acc[i],acc[i-1],p.z);else memcpy(acc[0],p.z,32);if(i<BATCH-1)padd_g(&p);}
  u64 iv[4];fe_inv(iv,acc[BATCH-1]);
  for(int i=BATCH-1;i>=0;i--){
    u64 zi[4],z2[4],x[4],y[4];
    if(i)M(zi,iv,acc[i-1]);else memcpy(zi,iv,32);
    M(iv,iv,pts[i].z);
    M(z2,zi,zi);M(x,pts[i].x,z2);M(y,pts[i].y,z2);M(y,y,zi);
    h160(x,(int)(y[0]&1),out[i]);
  }
}
/* ---------- targets ---------- */
typedef struct{int n;u8 h[20];char a[48];}tgt;
static tgt T[512];static int NT=0;static short TB[4096];
static const char*A58="123456789ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnopqrstuvwxyz";
static int dec58(const char*s,u8*h160){
  u8 b[25]={0};for(const char*p=s;*p;p++){const char*q=strchr(A58,*p);if(!q||!*p)return 0;unsigned c=q-A58;
    for(int j=24;j>=0;j--){c+=58*b[j];b[j]=c&255;c>>=8;}if(c)return 0;}
  u8 d1[32],d2[32];sha256(b,21,d1);sha256(d1,32,d2);if(memcmp(d2,b+21,4)||b[0]!=0)return 0;
  memcpy(h160,b+1,20);return 1;
}
static int load(const char*f){
  FILE*fp=fopen(f,"r");if(!fp){perror(f);return 0;}char ln[256];
  while(fgets(ln,sizeof ln,fp)&&NT<512){int n;char a[128];
    if(sscanf(ln," %d%*[,; \t]%127s",&n,a)!=2||n<20||n>160)continue;
    tgt*t=&T[NT];t->n=n;int ok=0;
    if(strlen(a)==40){ok=1;for(int i=0;i<20;i++){unsigned v;if(sscanf(a+2*i,"%2x",&v)!=1){ok=0;break;}t->h[i]=v;}}
    else ok=dec58(a,t->h);
    if(!ok){fprintf(stderr,"skip (invalid/checksum): %s",ln);continue;}
    snprintf(t->a,48,"%s",a);NT++;}
  fclose(fp);
  memset(TB,0,sizeof TB);
  for(int i=0;i<NT;i++){u32 w;memcpy(&w,T[i].h,4);unsigned s=w&4095;while(TB[s])s=(s+1)&4095;TB[s]=i+1;}
  return NT;
}
/* ---------- hit save: key + WIF + wallet backup, then stop ---------- */
static void b58enc(const u8 *in, size_t len, char *out) {
  size_t zeros = 0; while (zeros < len && in[zeros] == 0) zeros++;
  u8 tmp[64]; memcpy(tmp, in, len);
  char rev[128]; int ri = 0; size_t start = 0;
  while (start < len) {
    while (start < len && tmp[start] == 0) start++;
    if (start >= len) break;
    unsigned rem = 0;
    for (size_t i = start; i < len; i++) { unsigned cur = rem * 256 + tmp[i]; tmp[i] = (u8)(cur / 58); rem = cur % 58; }
    rev[ri++] = A58[rem];
  }
  size_t o = 0;
  for (size_t i = 0; i < zeros; i++) out[o++] = '1';
  for (int i = ri - 1; i >= 0; i--) out[o++] = rev[i];
  out[o] = '\0';
}
static void wif_encode(const u8 *key32, int compressed, char *out) {
  u8 payload[34]; payload[0] = 0x80; memcpy(payload + 1, key32, 32);
  size_t plen = 33;
  if (compressed) { payload[33] = 0x01; plen = 34; }
  u8 d1[32], d2[32]; sha256(payload, plen, d1); sha256(d1, 32, d2);
  u8 full[38]; memcpy(full, payload, plen); memcpy(full + plen, d2, 4);
  b58enc(full, plen + 4, out);
}
static void copy_file_0600(const char *src, const char *dst) {
  FILE *a = fopen(src, "rb"); if (!a) return;
  FILE *b = fopen(dst, "wb"); if (!b) { fclose(a); return; }
  char buf[4096]; size_t n; while ((n = fread(buf, 1, sizeof buf, a)) > 0) fwrite(buf, 1, n, b);
  fclose(a); fclose(b); chmod(dst, 0600);
}
static void save_hit(const tgt *m, const char *hx) {
  /* hx is 64 hex chars, big-endian private key. Write 3 files + backups/. */
  u8 key32[32]; for (int i = 0; i < 32; i++) { unsigned v; sscanf(hx + 2*i, "%2x", &v); key32[i] = (u8)v; }
  char wifC[64], wifU[64]; wif_encode(key32, 1, wifC); wif_encode(key32, 0, wifU);
  char ts[32]; time_t now = time(NULL); struct tm tmv; gmtime_r(&now, &tmv);
  strftime(ts, sizeof ts, "%Y-%m-%dT%H:%M:%SZ", &tmv);
  char fn_txt[64], fn_json[64], fn_wal[64];
  snprintf(fn_txt, sizeof fn_txt, "HIT-puzzle-%d.txt", m->n);
  snprintf(fn_json, sizeof fn_json, "HIT-puzzle-%d.json", m->n);
  snprintf(fn_wal, sizeof fn_wal, "WALLET-puzzle-%d.txt", m->n);
  FILE *f = fopen("found.txt", "a");
  if (f) { fprintf(f, "PUZZLE %d %s PRIVKEY %s\n", m->n, m->a, hx); fflush(f); fsync(fileno(f)); fclose(f); }
  f = fopen(fn_txt, "w");
  if (f) { fprintf(f, "BITCOIN PUZZLE HIT — puzzle #%d\ntimestamp: %s\naddress: %s\nprivate key (hex): %s\nWIF (compressed): %s\nWIF (uncompressed): %s\n", m->n, ts, m->a, hx, wifC, wifU); fclose(f); chmod(fn_txt, 0600); }
  f = fopen(fn_json, "w");
  if (f) { fprintf(f, "{\"puzzle\": %d, \"address\": \"%s\", \"timestamp\": \"%s\", \"private_key_hex\": \"%s\", \"wif_compressed\": \"%s\", \"wif_uncompressed\": \"%s\"}\n", m->n, m->a, ts, hx, wifC, wifU); fclose(f); chmod(fn_json, 0600); }
  f = fopen(fn_wal, "w");
  if (f) { fprintf(f, "%s\n", wifC); fclose(f); chmod(fn_wal, 0600); }
  mkdir("backups", 0700); chmod("backups", 0700);
  char dst[128];
  snprintf(dst, sizeof dst, "backups/%s", fn_txt); copy_file_0600(fn_txt, dst);
  snprintf(dst, sizeof dst, "backups/%s", fn_json); copy_file_0600(fn_json, dst);
  snprintf(dst, sizeof dst, "backups/%s", fn_wal); copy_file_0600(fn_wal, dst);
  printf("\n*** FOUND *** puzzle %d %s privkey %s\nWIF (compressed): %s\nKey saved to %s, %s, %s + backups/ — stopping.\n", m->n, m->a, hx, wifC, fn_txt, fn_json, fn_wal); fflush(stdout);
}
/* ---------- shared state / threads ---------- */
typedef struct{volatile u64 cnt[MAXT],beat[MAXT];volatile u64 restarts;volatile u64 found;}shm_t;
static shm_t*S;static int NTH=1;static int SEED_MODE=0;
static u64 now_ms(void){struct timespec ts;clock_gettime(CLOCK_MONOTONIC,&ts);return ts.tv_sec*1000ULL+ts.tv_nsec/1000000;}
static void rnd(void*b,size_t n){size_t o=0;while(o<n){ssize_t r=getrandom((u8*)b+o,n-o,0);if(r>0)o+=r;}}
static void hexs(const u64*k,char*o){sprintf(o,"%016llx%016llx%016llx%016llx",(unsigned long long)k[3],(unsigned long long)k[2],(unsigned long long)k[1],(unsigned long long)k[0]);}
static void* worker(void*arg){
  int id=(int)(long)arg;u32 (*out)[5]=malloc(sizeof(u32)*5*BATCH);
  while(!S->found){
    u64 r[5];rnd(r,sizeof r);const tgt*t=&T[r[4]%NT];int n=t->n;
    u64 k[4]={r[0],r[1],r[2],r[3]};
    for(int i=0;i<4;i++){int lo=i*64;if(n-1<=lo)k[i]=0;else if(n-1<lo+64)k[i]&=((1ULL<<(n-1-lo))-1);}
    k[(n-1)>>6]|=1ULL<<((n-1)&63);                       /* force range [2^(n-1), 2^n) */
    u64 k2[4]={k[0]+BATCH,k[1],k[2],k[3]};if(k2[0]<k[0]){if(!++k2[1])if(!++k2[2])++k2[3];}
    if((k2[(n)>>6]>>(n&63))&1){u64 b=k[0];k[0]-=BATCH;if(k[0]>b){if(!k[1]--){if(!k[2]--)k[3]--;}}}
    batch_hash(k,out);
    for(int i=0;i<BATCH;i++){
      if (S->found) break;
      for(unsigned s=out[i][0]&4095;TB[s];s=(s+1)&4095){const tgt*m=&T[TB[s]-1];
        if(!memcmp(m->h,out[i],20)){u64 kk[4]={k[0]+i,k[1],k[2],k[3]};if(kk[0]<k[0]){if(!++kk[1])if(!++kk[2])++kk[3];}
          char hx[80];hexs(kk,hx);
          if (!S->found) { S->found = 1; save_hit(m, hx); }
          break;}}
    }
    if (S->found) break;
    S->cnt[id]+=BATCH;S->beat[id]=now_ms();
  }
  return 0;
}
/* ---------- seed mode (v1.3.0): BIP39-word candidates, NO checksum filter ----------
 * Random 12-word phrases from the BIP39 English wordlist are derived WITHOUT
 * checksum validation: checksum-invalid phrases are KEPT, not discarded.
 * (Genesis Block / Movie Enigma lesson: a winning seed need not have a valid
 * BIP39 checksum.) For each candidate, PBKDF2-HMAC-SHA512 (64-byte seed) is
 * tried under 6 constructions: salts "mnemonic" and "mnemonicSatoshi Nakamoto"
 * at 2048 / 181505 / 200913 rounds. Private key = seed[0:32] (direct; no BIP32
 * derivation paths in this version). NOTE: the 181505/200913-round constructions
 * are ~100x slower per candidate than 2048 rounds — that is expected; status
 * line reports candidates/sec. Implementation detail: the three round counts
 * for one salt share one PBKDF2 U-chain (snapshots at 2048/181505/200913),
 * which is mathematically identical to running each construction separately. */
static const char *const SEED_SALTS[2]={"mnemonic","mnemonicSatoshi Nakamoto"};
static const u32 SEED_ROUNDS[3]={2048,181505,200913};
static int word_off[2049];static int words_ready=0;
static void words_init(void){
  if(words_ready)return;
  int idx=0;word_off[0]=0;
  for(const char*p=BIP39_WORDS;*p;p++)if(*p==' ')word_off[++idx]=(int)(p-BIP39_WORDS)+1;
  word_off[2048]=(int)strlen(BIP39_WORDS)+1;words_ready=1;
}
static int word_len(int i){return word_off[i+1]-word_off[i]-1;}
static void addr_from_h160(const u8*h,char*out){ /* P2PKH base58check */
  u8 payload[21];payload[0]=0;memcpy(payload+1,h,20);
  u8 d1[32],d2[32];sha256(payload,21,d1);sha256(d1,32,d2);
  u8 full[25];memcpy(full,payload,21);memcpy(full+21,d2,4);b58enc(full,25,out);
}
static void save_seed_hit(const tgt*m,const char*mnemonic,const char*salt,u32 rounds,const u8*seed,const u8*key32){
  char wifC[64],wifU[64];wif_encode(key32,1,wifC);wif_encode(key32,0,wifU);
  char addr[48];addr_from_h160(m->h,addr);
  char khx[65],shx[129];
  for(int i=0;i<32;i++)sprintf(khx+2*i,"%02x",key32[i]);
  for(int i=0;i<64;i++)sprintf(shx+2*i,"%02x",seed[i]);
  char ts[32];time_t now=time(NULL);struct tm tmv;gmtime_r(&now,&tmv);
  strftime(ts,sizeof ts,"%Y-%m-%dT%H:%M:%SZ",&tmv);
  char fn[64];snprintf(fn,sizeof fn,"HIT-seed-%d.txt",m->n);
  FILE*f=fopen("found.txt","a");
  if(f){fprintf(f,"PUZZLE %d %s SEED-MODE mnemonic=\"%s\" salt=\"%s\" rounds=%u PRIVKEY %s\n",m->n,addr,mnemonic,salt,rounds,khx);fflush(f);fsync(fileno(f));fclose(f);}
  int fd=open(fn,O_WRONLY|O_CREAT|O_TRUNC,0600);
  if(fd>=0){f=fdopen(fd,"w");
    if(f){fprintf(f,"BITCOIN PUZZLE HIT (seed mode) — puzzle #%d\ntimestamp: %s\naddress: %s\nmnemonic: %s\nconstruction: PBKDF2-HMAC-SHA512 salt=\"%s\" rounds=%u, privkey=seed[0:32]\nseed (hex): %s\nprivate key (hex): %s\nWIF (compressed): %s\nWIF (uncompressed): %s\n",m->n,ts,addr,mnemonic,salt,rounds,shx,khx,wifC,wifU);fclose(f);chmod(fn,0600);}}
  printf("\n*** FOUND (seed mode) *** puzzle %d %s\nmnemonic: %s\nsalt=\"%s\" rounds=%u privkey %s\nWIF (compressed): %s\nSaved to %s — stopping.\n",m->n,addr,mnemonic,salt,rounds,khx,wifC,fn);fflush(stdout);
}
/* Check one derived seed against targets; on hit save + set found. Returns 1 on hit. */
static int seed_check(const char*mnemonic,const char*salt,u32 rounds,const u8*seed){
  u64 k[4];for(int i=0;i<4;i++){u64 w=0;for(int j=0;j<8;j++)w=(w<<8)|seed[8*(3-i)+j];k[i]=w;}
  /* reject 0 and >= curve order n (astronomically unlikely, but be correct) */
  static const u64 NN[4]={0xBFD25E8CD0364141ULL,0xBAAEDCE6AF48A03BULL,0xFFFFFFFFFFFFFFFEULL,0xFFFFFFFFFFFFFFFFULL};
  int ge=1;for(int i=3;i>=0;i--){if(k[i]!=NN[i]){ge=k[i]>NN[i];break;}}
  if((!k[0]&&!k[1]&&!k[2]&&!k[3])||ge)return 0;
  pt p;pmul(&p,k);u64 zi[4],z2[4],x[4],y[4];fe_inv(zi,p.z);M(z2,zi,zi);M(x,p.x,z2);M(y,p.y,z2);M(y,y,zi);
  u32 o[5];h160(x,(int)(y[0]&1),o);
  for(unsigned s=o[0]&4095;TB[s];s=(s+1)&4095){const tgt*m=&T[TB[s]-1];
    if(!memcmp(m->h,o,20)){if(!S->found){S->found=1;save_seed_hit(m,mnemonic,salt,rounds,seed,seed);}return 1;}}
  return 0;
}
static void* seed_worker(void*arg){
  int id=(int)(long)arg;
  while(!S->found){
    /* random 12 words, NO checksum validation — invalid phrases kept on purpose */
    uint16_t idx[12];rnd(idx,sizeof idx);
    char mnemonic[128];int pos=0;
    for(int i=0;i<12;i++){int w=idx[i]&2047;int L=word_len(w);
      if(i)mnemonic[pos++]=' ';
      memcpy(mnemonic+pos,BIP39_WORDS+word_off[w],L);pos+=L;}
    mnemonic[pos]=0;
    hmac512_ctx c;hmac512_init(&c,(const u8*)mnemonic,(size_t)pos);
    for(int si=0;si<2&&!S->found;si++){
      const char*salt=SEED_SALTS[si];size_t slen=strlen(salt);
      u8 msg[64];memcpy(msg,salt,slen);msg[slen]=0;msg[slen+1]=0;msg[slen+2]=0;msg[slen+3]=1;
      u8 u[64],t[64];hmac512(&c,msg,slen+4,u);memcpy(t,u,64);
      int snap=0;
      for(u32 r=1;r<=SEED_ROUNDS[2];r++){
        if(r>1){hmac512(&c,u,64,u);for(int j=0;j<64;j++)t[j]^=u[j];}
        if(snap<3&&r==SEED_ROUNDS[snap]){
          if(seed_check(mnemonic,salt,SEED_ROUNDS[snap],t))break;
          snap++;
        }
        if(S->found)break;
      }
    }
    S->cnt[id]++;S->beat[id]=now_ms();
  }
  return 0;
}
static void run_child(void){
#ifdef __linux__
  prctl(PR_SET_PDEATHSIG,SIGKILL);
#endif
  pthread_t th[MAXT];u64 t=now_ms();for(int i=0;i<NTH;i++)S->beat[i]=t;
  for(int i=0;i<NTH;i++)pthread_create(&th[i],0,SEED_MODE?seed_worker:worker,(void*)(long)i);
  for(int i=0;i<NTH;i++)pthread_join(th[i],0);
  /* All workers stopped — either a hit (S->found) or an error. Child exits. */
}
static pid_t child=0;static void onint(int s){(void)s;if(child)kill(child,SIGKILL);printf("\nstopped\n");_exit(0);}
/* ---------- selftest ---------- */
static void hx20(const u32*o,char*s){const u8*b=(const u8*)o;for(int i=0;i<20;i++)sprintf(s+2*i,"%02x",b[i]);}
static int selftest(void){
  int ok=1;char s[48];u32 o[5];
  u64 a[4]={0x123456789abcdefULL,0xfedcba987654321ULL,5,7},b[4],c[4];fe_inv(b,a);fe_mul(c,a,b);
  int fe=(c[0]==1&&!c[1]&&!c[2]&&!c[3]);printf("field inverse: %s\n",fe?"PASS":"FAIL");ok&=fe;
  u64 one[4]={1,0,0,0};pt p;pmul(&p,one);u64 zi[4],z2[4],x[4],y[4];fe_inv(zi,p.z);M(z2,zi,zi);M(x,p.x,z2);M(y,p.y,z2);M(y,y,zi);
  h160(x,y[0]&1,o);hx20(o,s);int k1=!strcmp(s,"751e76e8199196d454941c45d1b3a323f1433bd6");printf("key=1 hash160 %s: %s\n",s,k1?"PASS":"FAIL");ok&=k1;
  u32 (*out)[5]=malloc(sizeof(u32)*5*BATCH);u64 k[4];rnd(k,8);k[0]=(k[0]&((1ULL<<60)-1))|(1ULL<<59);k[1]=k[2]=k[3]=0;
  batch_hash(k,out);int idx[4]={0,1,500,BATCH-1},bo=1;
  for(int j=0;j<4;j++){u64 kk[4]={k[0]+idx[j],0,0,0};pt q;pmul(&q,kk);fe_inv(zi,q.z);M(z2,zi,zi);M(x,q.x,z2);M(y,q.y,z2);M(y,y,zi);h160(x,y[0]&1,o);if(memcmp(o,out[idx[j]],20))bo=0;}
  printf("batch vs scalar-mul: %s\n",bo?"PASS":"FAIL");ok&=bo;
  u8 d[32];sha256((const u8*)"abc",3,d);int sh=(d[0]==0xba&&d[1]==0x78&&d[31]==0xad);printf("sha256(abc): %s\n",sh?"PASS":"FAIL");ok&=sh;
  /* v1.3.0 seed-mode tests */
  {u8 d512[64];sha512((const u8*)"abc",3,d512);
   static const u8 exp512[64]={0xdd,0xaf,0x35,0xa1,0x93,0x61,0x7a,0xba,0xcc,0x41,0x73,0x49,0xae,0x20,0x41,0x31,0x12,0xe6,0xfa,0x4e,0x89,0xa9,0x7e,0xa2,0x0a,0x9e,0xee,0xe6,0x4b,0x55,0xd3,0x9a,0x21,0x92,0x99,0x2a,0x27,0x4f,0xc1,0xa8,0x36,0xba,0x3c,0x23,0xa3,0xfe,0xeb,0xbd,0x45,0x4d,0x44,0x23,0x64,0x3c,0xe8,0x0e,0x2a,0x9a,0xc9,0x4f,0xa5,0x4c,0xa4,0x9f};
   int s5=!memcmp(d512,exp512,64);printf("sha512(abc): %s\n",s5?"PASS":"FAIL");ok&=s5;}
  {u8 out[64];pbkdf2_sha512((const u8*)"password",8,(const u8*)"salt",4,1,out);
   static const u8 expP[64]={0x86,0x7f,0x70,0xcf,0x1a,0xde,0x02,0xcf,0xf3,0x75,0x25,0x99,0xa3,0xa5,0x3d,0xc4,0xaf,0x34,0xc7,0xa6,0x69,0x81,0x5a,0xe5,0xd5,0x13,0x55,0x4e,0x1c,0x8c,0xf2,0x52,0xc0,0x2d,0x47,0x0a,0x28,0x5a,0x05,0x01,0xba,0xd9,0x99,0xbf,0xe9,0x43,0xc0,0x8f,0x05,0x02,0x35,0xd7,0xd6,0x8b,0x1d,0xa5,0x5e,0x63,0xf7,0x3b,0x60,0xa5,0x7f,0xce};
   int pp=!memcmp(out,expP,64);printf("pbkdf2-hmac-sha512(password,salt,1): %s\n",pp?"PASS":"FAIL");ok&=pp;}
  {const char*m="abandon abandon abandon abandon abandon abandon abandon abandon abandon abandon abandon about";
   u8 out[64];pbkdf2_sha512((const u8*)m,strlen(m),(const u8*)"mnemonicTREZOR",14,2048,out);
   static const u8 expB[64]={0xc5,0x52,0x57,0xc3,0x60,0xc0,0x7c,0x72,0x02,0x9a,0xeb,0xc1,0xb5,0x3c,0x05,0xed,0x03,0x62,0xad,0xa3,0x8e,0xad,0x3e,0x3e,0x9e,0xfa,0x37,0x08,0xe5,0x34,0x95,0x53,0x1f,0x09,0xa6,0x98,0x75,0x99,0xd1,0x82,0x64,0xc1,0xe1,0xc9,0x2f,0x2c,0xf1,0x41,0x63,0x0c,0x7a,0x3c,0x4a,0xb7,0xc8,0x1b,0x2f,0x00,0x16,0x98,0xe7,0x46,0x3b,0x04};
   int bp=!memcmp(out,expB,64);printf("bip39 seed vector (TREZOR): %s\n",bp?"PASS":"FAIL");ok&=bp;}
  {words_init();int cnt=0;for(const char*p=BIP39_WORDS;*p;p++)if(*p==' ')cnt++;cnt++;
   int wl=(cnt==2048&&word_len(0)==7&&!memcmp(BIP39_WORDS+word_off[0],"abandon",7)
           &&word_len(2047)==3&&!memcmp(BIP39_WORDS+word_off[2047],"zoo",3));
   printf("bip39 wordlist (%d words, abandon..zoo): %s\n",cnt,wl?"PASS":"FAIL");ok&=wl;}
  {const char*m="abandon abandon abandon abandon abandon abandon abandon abandon abandon abandon abandon abandon";
   u8 out[64];pbkdf2_sha512((const u8*)m,strlen(m),(const u8*)"mnemonic",8,2048,out);
   static const u8 expI[64]={0x94,0xcf,0xb8,0x1f,0x13,0x5f,0x8d,0x85,0xd7,0x87,0xa8,0x41,0x73,0xcf,0x1e,0x9f,0xc5,0x17,0x92,0xf3,0x72,0x3e,0x2b,0x93,0xa1,0x62,0xfa,0x57,0xa0,0x33,0x70,0xfd,0x80,0x97,0x1d,0x02,0x6e,0xed,0x30,0x05,0x44,0x11,0x6d,0xfe,0xe4,0xd5,0xb3,0x75,0xc7,0x7e,0xa8,0x6b,0x65,0xdf,0xd4,0x4e,0x2e,0xcd,0xa5,0x80,0x44,0x68,0x4f,0xe0};
   int ip=!memcmp(out,expI,64);printf("checksum-invalid phrase derives (abandon x12): %s\n",ip?"PASS":"FAIL");ok&=ip;}
  printf("SELFTEST %s\n",ok?"PASS":"FAIL");return ok;
}
int main(int ac,char**av){
  if(ac>1&&!strcmp(av[1],"--test-hit")){
    /* Synthetic hit test only: save hit files for puzzle #1, key 1, exit 0. */
    tgt m; m.n = 1; strncpy(m.a, "1BgGZ9tcN4rm9KBzDn7KprQz87SZ26SAMH", 47);
    save_hit(&m, "0000000000000000000000000000000000000000000000000000000000000001");
    printf("[test-hit] wrote hit files, stopping (exit 0)\n");
    return 0;
  }
  if(ac>1&&!strcmp(av[1],"--selftest"))return !selftest();
  if(ac>2&&!strcmp(av[1],"--hash")){u64 k[4]={0};const char*h=av[2];size_t L=strlen(h);for(size_t i=0;i<L;i++){unsigned v;sscanf((char[]){h[i],0},"%x",&v);for(int j=3;j>0;j--)k[j]=(k[j]<<4)|(k[j-1]>>60);k[0]=(k[0]<<4)|v;}
    pt p;pmul(&p,k);u64 zi[4],z2[4],x[4],y[4];fe_inv(zi,p.z);M(z2,zi,zi);M(x,p.x,z2);M(y,p.y,z2);M(y,y,zi);u32 o[5];char s[48];h160(x,y[0]&1,o);hx20(o,s);puts(s);return 0;}
  int ai=1;if(ac>1&&!strcmp(av[1],"--seed")){SEED_MODE=1;ai=2;}
  if(ac<=ai){fprintf(stderr,"VM NFSW v" VER "\nusage: %s targets.txt [threads] [watchdog_sec] | --seed targets.txt [threads] [watchdog_sec] | --selftest | --hash <privhex>\n",av[0]);return 1;}
  if(!selftest()){fprintf(stderr,"refusing to run: selftest failed\n");return 2;}
  if(SEED_MODE)words_init();
  if(!load(av[ai])){fprintf(stderr,"no valid targets\n");return 1;}
  NTH=ac>ai+1?atoi(av[ai+1]):(int)sysconf(_SC_NPROCESSORS_ONLN);if(NTH<1)NTH=1;if(NTH>MAXT)NTH=MAXT;
  int wd=ac>ai+2?atoi(av[ai+2]):(SEED_MODE?30:10);if(wd<3)wd=3;
  S=mmap(0,sizeof(shm_t),PROT_READ|PROT_WRITE,MAP_SHARED|MAP_ANONYMOUS,-1,0);
  signal(SIGINT,onint);signal(SIGTERM,onint);
  printf("VM NFSW v" VER " | %s | %d targets | %d VM modules | watchdog %ds | found.txt on hit\n",SEED_MODE?"SEED mode (no checksum filter, 6 PBKDF2 constructions)":"range mode",NT,NTH,wd);
  u64 t0=now_ms(),lastc=0,lastt=t0;
  while(1){
    if (S->found) { printf("\nFOUND — puzzle solved, key + wallet backup saved. Stopping, not restarting.\n"); return 0; }
    if(!child){child=fork();if(child==0){run_child();_exit(0);}if(child<0){perror("fork");return 1;}}
    sleep(1);
    int st;pid_t w=waitpid(child,&st,WNOHANG);int dead=(w==child);u64 n=now_ms();
    if (dead && S->found) { printf("\nFOUND — puzzle solved, key + wallet backup saved. Stopping, not restarting.\n"); return 0; }
    for(int i=0;i<NTH&&!dead;i++)if(n-S->beat[i]>(u64)wd*1000){fprintf(stderr,"\nwatchdog: VM%d stalled -> restarting\n",i);kill(child,SIGKILL);waitpid(child,&st,0);dead=1;}
    if(dead){if(w==child)fprintf(stderr,"\nwatchdog: child died -> restarting\n");child=0;S->restarts++;continue;}
    u64 tot=0;for(int i=0;i<NTH;i++)tot+=S->cnt[i];
    double sp=(tot-lastc)*1000.0/(double)(n-lastt+1);lastc=tot;lastt=n;
    if(SEED_MODE)printf("\r%.0fs | %.2f candidates/s | total %llu candidates | restarts %llu   ",(n-t0)/1000.0,sp,(unsigned long long)tot,(unsigned long long)S->restarts);
    else printf("\r%.0fs | %.2f Mkeys/s | total %.3e | restarts %llu   ",(n-t0)/1000.0,sp/1e6,(double)tot,(unsigned long long)S->restarts);
    fflush(stdout);
  }
}
