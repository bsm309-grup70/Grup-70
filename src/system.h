/*
 * system.h
 *
 * Projedeki ortak yapıları bu dosyada topladım. Hemen hemen her .c dosyası
 * bunu include ediyor.
 *
 *   Oge         -> tamponlarda dolaşan tamsayı (yanında birkaç ölçüm bilgisi var)
 *   Tampon      -> sınırlı tampon (bounded buffer), kendi mutex'i ve koşul değişkenleriyle
 *   IsParcacigi -> bir üretici ya da tüketici thread'in ayarları, durumu ve sayaçları
 *   Sistem      -> hepsini bir arada tutan ana yapı
 *
 * Senkronizasyon için aldığım kararlar:
 *   - Her tamponun ayrı bir mutex'i var. Tamponun içeriğini (dizi, bas, adet)
 *     sadece bu mutex elimdeyken değiştiriyorum.
 *   - Kilitlenmeyi bulabilmek için "hangi thread hangi kilidi tutuyor, neyi
 *     bekliyor" bilgisini de tutmam gerekti. Bu bilgileri tek bir global mutex
 *     (graf_kilidi) koruyor. İzleyici thread bu mutex'i alıp hepsinin
 *     aynı andaki halini (snapshot) okuyor.
 *   - Sayaçları C11 atomic yaptım. Böylece izleyici ve main thread onları
 *     okurken race condition olmuyor.
 */
#ifndef SYSTEM_H
#define SYSTEM_H

#include "config.h"

#include <pthread.h>
#include <stdatomic.h>

/* Bekleme fonksiyonlarının dönüş değerleri */
#define SONUC_TAMAM   0    /* işlem başarılı                                         */
#define SONUC_IPTAL   1    /* izleyici bu thread'i kilitlenmeyi çözmek için kurban seçti */
#define SONUC_DURDUR  2    /* süre doldu, program kapanıyor                           */

/* Beklerken kaç ms'de bir uyanıp iptal/durdur bayraklarına bakacağım */
#define BEKLEME_DILIMI_MS 20

/* Thread'in o anki durumu. İzleyici kimin ne beklediğini buradan anlıyor. */
typedef enum {
    DURUM_CALISIYOR = 0,    /* bir şey yapıyor (ya da henüz başlamadı)  */
    DURUM_UYUYOR,           /* üretim aralığı / işlem süresi kadar uyuyor */
    DURUM_KILIT_BEKLIYOR,   /* bir tamponun mutex'ini bekliyor            */
    DURUM_DOLU_BEKLIYOR,    /* tampon dolu, yer açılmasını bekliyor       */
    DURUM_BOS_BEKLIYOR,     /* tampon boş, öğe gelmesini bekliyor         */
    DURUM_BITTI             /* thread bitti                                */
} IpDurumu;

/* Tamponlarda taşınan öğe */
typedef struct {
    long no;                /* her öğeye verdiğim sıra numarası (benzersiz)              */
    int deger;              /* üretilen sayı                                            */
    long long eklenme_ns;   /* tampona girdiği an, bekleme süresini bununla hesaplıyorum */
    long long cikarma_ns;   /* tampondan çıktığı an, geri alma (rollback) için lazım     */
} Oge;

/* Sınırlı tampon */
typedef struct {
    int indeks;             /* 0=A, 1=B ...                       */
    char ad;                /* 'A', 'B' ...                       */
    int kapasite;
    Oge *dizi;              /* dairesel (circular) dizi            */
    int bas;                /* en eski öğenin yeri                 */
    _Atomic int adet;       /* tamponda kaç öğe var                */

    pthread_mutex_t kilit;      /* karşılıklı dışlama (mutual exclusion) */
    pthread_cond_t dolu_degil;  /* yer açılınca üreticileri uyandırmak için */
    pthread_cond_t bos_degil;   /* öğe gelince tüketicileri uyandırmak için */

    int sahip;              /* kilidi tutan thread'in indeksi, kimse tutmuyorsa -1 (graf_kilidi korur) */

    /* İstatistikler */
    atomic_long eklenen, cikarilan;
    atomic_long kilit_alma, cekisme;        /* toplam kilit alma / beklemek zorunda kalınan alma */
    atomic_llong oge_bekleme_ns;            /* öğelerin tamponda geçirdiği toplam süre          */
    _Atomic int en_yuksek_doluluk;
} Tampon;

struct Sistem;

/* Bir üretici ya da tüketici thread */
typedef struct {
    int indeks;             /* sis->ip dizisindeki yeri              */
    IpAyar ayar;            /* config dosyasından gelen ayarlar      */
    pthread_t tid;
    struct Sistem *sis;
    unsigned int rastgele;  /* rand_r için seed                       */

    /* İzleyicinin okuduğu kısım (graf_kilidi ile korunuyor) */
    IpDurumu durum;
    int bekledigi;          /* beklediği tamponun indeksi, yoksa -1   */
    unsigned int tutulan;   /* tuttuğu kilitler, bit maskesi (bit i = tampon i) */
    long long bekleme_baslangic_ns;
    atomic_int iptal;       /* izleyici kurban seçince 1 yapıyor      */
    int bloke_bildirildi;   /* bu uzun beklemeyi zaten logladım mı    */

    /* Ölçümler */
    atomic_long uretilen;   /* üretici: ürettiği; aktarıcı: diğer tampona eklediği */
    atomic_long tuketilen;  /* tüketicinin tükettiği öğe sayısı                     */
    atomic_long atilan;     /* kurban seçildiği için attığı öğe sayısı              */
    atomic_long geri_alma;  /* iç içe kilit modunda geri aldığı işlem sayısı        */
    atomic_long kilit_alma, cekisme;
    atomic_llong kilit_bekleme_ns, dolu_bekleme_ns, bos_bekleme_ns;
} IsParcacigi;

/* Bütün sistem */
typedef struct Sistem {
    Yapilandirma ayar;
    Tampon tampon[MAKS_TAMPON];
    IsParcacigi ip[MAKS_IP];
    int ip_sayisi;

    pthread_mutex_t graf_kilidi;    /* kilit sahipliği ve bekleme bilgilerini koruyor */
    atomic_int durdur;              /* 1 olunca bütün thread'ler duruyor               */
    atomic_long oge_sayaci;         /* öğelere numara vermek için                      */

    /* Kilitlenme izleyicisi */
    pthread_t izleyici;
    int izleme_ms;                  /* izleyici kaç ms'de bir bakıyor                  */
    atomic_int kilitlenme_sayisi;
    atomic_llong kilitlenme_cozum_ns; /* bulunan kilitlenmelerin oluşma-tespit süreleri toplamı */
} Sistem;

#endif /* SYSTEM_H */
