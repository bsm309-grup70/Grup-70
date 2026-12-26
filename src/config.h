/*
 * config.h
 *
 * Yapılandırma dosyasını okuyan kısım (config parser).
 *
 * Ödevde verilen satır biçimleri:
 *   A[22]    -> A tamponunun kapasitesi 22
 *   t:20     -> program 20 saniye çalışıp düzgünce kapanacak
 *   P1>A     -> P1 üreticisi A tamponuna üretiyor
 *   A>C1     -> C1 tüketicisi A tamponundan tüketiyor
 *   B>C3>A   -> C3, B'den alıp işliyor ve sonucu A'ya ekliyor (aktarıcı tüketici)
 *   P1:2     -> P1 her 2 ms'de bir öğe üretiyor
 *   C1:2     -> C1 her öğe için 2 ms işlem yapıyor (hesaplamayı uyuyarak taklit ediyorum)
 *
 * Bizim eklediğimiz satır (isteğe bağlı):
 *   ic_ice_kilit:1 -> aktarıcı tüketiciler girdi tamponunun kilidini bırakmadan
 *                     çıktı tamponunun kilidini de istiyor. Deney 3'teki yapay
 *                     kilitlenmeyi bununla oluşturuyoruz.
 *
 * "//" ya da "#" ile başlayan kısımları yorum sayıp atlıyorum.
 */
#ifndef CONFIG_H
#define CONFIG_H

#define MAKS_TAMPON 26      /* A..Z, en fazla 26 tampon                */
#define MAKS_IP     64      /* en fazla 64 thread                      */
#define ID_UZUNLUK  8       /* "P12", "C10" gibi isimlere yetiyor      */

/* Thread türleri */
typedef enum { TUR_URETICI = 0, TUR_TUKETICI = 1 } IpTuru;

/* Bir tamponun ayarları */
typedef struct {
    int tanimli;            /* dosyada A[..] satırı var mı      */
    int kapasite;           /* tampon kaç eleman alıyor          */
} TamponAyar;

/* Bir thread'in ayarları */
typedef struct {
    char id[ID_UZUNLUK];    /* "P1", "C3" ...                              */
    IpTuru tur;             /* üretici mi tüketici mi                      */
    int girdi;              /* tükettiği tampon (0=A ... 25=Z), yoksa -1   */
    int cikti;              /* ürettiği tampon, yoksa -1                   */
    int sure_ms;            /* üretim aralığı ya da işlem süresi (ms)      */
} IpAyar;

/* Dosyadan okunan her şey */
typedef struct {
    TamponAyar tampon[MAKS_TAMPON];
    int calisma_sn;         /* t değeri                         */
    int ic_ice_kilit;       /* 1 ise iç içe kilit modu (deney 3) */
    IpAyar ip[MAKS_IP];
    int ip_sayisi;
} Yapilandirma;

/*
 * Dosyayı okuyup 'y'yi dolduruyor.
 * Sorun yoksa 0, hata varsa -1 döner. Hataları satır numarasıyla stderr'e yazıyorum.
 */
int yapilandirma_oku(const char *dosya_yolu, Yapilandirma *y);

/* Okunan ayarları ekrana okunaklı şekilde yazar. */
void yapilandirma_yazdir(const Yapilandirma *y);

/* Tampon indeksini harfe çevirir (0 -> 'A'). */
char tampon_harfi(int indeks);

#endif /* CONFIG_H */
