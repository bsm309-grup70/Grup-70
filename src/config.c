/*
 * config.c
 *
 * Dosyayı satır satır okuyorum. Her satırın neye benzediğine bakıp (A[22] mi,
 * t:20 mi, P1>A mı...) ilgili alanı dolduruyorum. Dosya bitince de genel
 * kontroller yapıyorum: tanımsız tampon kullanılmış mı, bir thread'e süre
 * verilmiş mi, en az 3 thread var mı gibi.
 */
#include "config.h"
#include "common/utils.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SATIR_UZUNLUK 256

char tampon_harfi(int indeks)
{
    return (char)('A' + indeks);
}

/* Satırda "//" ya da "#" varsa oradan sonrasını siliyorum. */
static void yorumu_sil(char *s)
{
    char *p = strstr(s, "//");
    if (p)
        *p = '\0';
    p = strchr(s, '#');
    if (p)
        *p = '\0';
}

/* Bütün boşlukları siliyorum, böylece "P1 > A" yazılsa da sorun olmuyor. */
static void bosluklari_sil(char *s)
{
    char *yaz = s;
    for (char *oku = s; *oku; oku++)
        if (!isspace((unsigned char)*oku))
            *yaz++ = *oku;
    *yaz = '\0';
}

/* "P12" ya da "C3" gibi geçerli bir thread ismi mi? (P/C + rakamlar) */
static int gecerli_kimlik(const char *s, size_t uzunluk)
{
    if (uzunluk < 2 || uzunluk >= ID_UZUNLUK)
        return 0;
    if (s[0] != 'P' && s[0] != 'C')
        return 0;
    for (size_t i = 1; i < uzunluk; i++)
        if (!isdigit((unsigned char)s[i]))
            return 0;
    return 1;
}

/* Tek büyük harfse tampon adıdır, indeksini döndürüyorum. Değilse -1. */
static int tampon_indeksi(const char *s, size_t uzunluk)
{
    if (uzunluk == 1 && s[0] >= 'A' && s[0] <= 'Z')
        return s[0] - 'A';
    return -1;
}

/*
 * Aynı thread dosyada birden fazla satırda geçiyor (P1>A ve P1:2 gibi).
 * Bu yüzden önce listede arıyorum, yoksa yeni kayıt açıyorum.
 * Türünü isminin ilk harfinden (P/C) anlıyorum.
 */
static IpAyar *ip_bul_veya_ekle(Yapilandirma *y, const char *id, size_t uzunluk)
{
    for (int i = 0; i < y->ip_sayisi; i++)
        if (strlen(y->ip[i].id) == uzunluk && strncmp(y->ip[i].id, id, uzunluk) == 0)
            return &y->ip[i];

    if (y->ip_sayisi >= MAKS_IP)
        return NULL;

    IpAyar *yeni = &y->ip[y->ip_sayisi++];
    memset(yeni, 0, sizeof(*yeni));
    memcpy(yeni->id, id, uzunluk);
    yeni->id[uzunluk] = '\0';
    yeni->tur = (id[0] == 'P') ? TUR_URETICI : TUR_TUKETICI;
    yeni->girdi = -1;
    yeni->cikti = -1;
    yeni->sure_ms = -1;           /* -1: süresi henüz verilmedi demek */
    return yeni;
}

/* Yorumu ve boşlukları temizlenmiş tek bir satırı işler. Hatalıysa -1 döner. */
static int satir_isle(Yapilandirma *y, char *s, int satir_no, const char *dosya)
{
    size_t n = strlen(s);
    char *ok1 = strchr(s, '>');
    char *iki_nokta = strchr(s, ':');

    /* 1) Tampon satırı: A[22] */
    if (n >= 4 && isupper((unsigned char)s[0]) && s[1] == '[' && s[n - 1] == ']') {
        int kap = atoi(s + 2);
        if (kap <= 0) {
            fprintf(stderr, "%s:%d: tampon kapasitesi pozitif olmalı: %s\n", dosya, satir_no, s);
            return -1;
        }
        y->tampon[s[0] - 'A'].tanimli = 1;
        y->tampon[s[0] - 'A'].kapasite = kap;
        return 0;
    }

    /* 2) Çalışma süresi: t:20 */
    if (s[0] == 't' && s[1] == ':') {
        y->calisma_sn = atoi(s + 2);
        if (y->calisma_sn <= 0) {
            fprintf(stderr, "%s:%d: t değeri pozitif olmalı: %s\n", dosya, satir_no, s);
            return -1;
        }
        return 0;
    }

    /* 3) Bizim eklediğimiz iç içe kilit ayarı: ic_ice_kilit:1 */
    if (strncmp(s, "ic_ice_kilit:", 13) == 0) {
        y->ic_ice_kilit = atoi(s + 13) ? 1 : 0;
        return 0;
    }

    /* 4) Süre satırı: P1:2 ya da C1:2 ('>' yok, ':' var) */
    if (iki_nokta && !ok1) {
        size_t id_uz = (size_t)(iki_nokta - s);
        if (!gecerli_kimlik(s, id_uz)) {
            fprintf(stderr, "%s:%d: geçersiz iş parçacığı kimliği: %s\n", dosya, satir_no, s);
            return -1;
        }
        IpAyar *ip = ip_bul_veya_ekle(y, s, id_uz);
        if (!ip) {
            fprintf(stderr, "%s:%d: en fazla %d iş parçacığı tanımlanabilir\n", dosya, satir_no, MAKS_IP);
            return -1;
        }
        ip->sure_ms = atoi(iki_nokta + 1);
        if (ip->sure_ms <= 0) {
            fprintf(stderr, "%s:%d: süre pozitif olmalı (ms): %s\n", dosya, satir_no, s);
            return -1;
        }
        return 0;
    }

    /* 5) Bağlantı satırları: P1>A, A>C1, B>C3>A ('>' sayısına bakıyorum) */
    if (ok1) {
        char *ok2 = strchr(ok1 + 1, '>');
        size_t uz1 = (size_t)(ok1 - s);

        /* 5a) Üretici: P1>A */
        if (!ok2 && s[0] == 'P') {
            int t = tampon_indeksi(ok1 + 1, strlen(ok1 + 1));
            if (!gecerli_kimlik(s, uz1) || t < 0) {
                fprintf(stderr, "%s:%d: üretici satırı 'P1>A' biçiminde olmalı: %s\n", dosya, satir_no, s);
                return -1;
            }
            IpAyar *ip = ip_bul_veya_ekle(y, s, uz1);
            if (!ip)
                return -1;
            ip->cikti = t;
            return 0;
        }

        /* 5b) Tüketici: A>C1 ya da B>C3>A (ikinci '>' varsa aktarıcı) */
        int girdi = tampon_indeksi(s, uz1);
        char *id = ok1 + 1;
        size_t id_uz = ok2 ? (size_t)(ok2 - id) : strlen(id);
        int cikti = ok2 ? tampon_indeksi(ok2 + 1, strlen(ok2 + 1)) : -1;

        if (girdi < 0 || !gecerli_kimlik(id, id_uz) || id[0] != 'C' || (ok2 && cikti < 0)) {
            fprintf(stderr, "%s:%d: tüketici satırı 'A>C1' veya 'B>C3>A' biçiminde olmalı: %s\n",
                    dosya, satir_no, s);
            return -1;
        }
        IpAyar *ip = ip_bul_veya_ekle(y, id, id_uz);
        if (!ip)
            return -1;
        ip->girdi = girdi;
        ip->cikti = cikti;
        return 0;
    }

    fprintf(stderr, "%s:%d: tanınmayan satır: %s\n", dosya, satir_no, s);
    return -1;
}

/* Dosyanın hepsi okunduktan sonra ayarlar birbiriyle tutarlı mı diye bakıyorum. */
static int tutarlilik_kontrolu(const Yapilandirma *y)
{
    int hata = 0;

    if (y->calisma_sn <= 0) {
        fprintf(stderr, "Yapılandırma hatası: çalışma süresi (t:...) verilmemiş\n");
        hata = 1;
    }
    if (y->ip_sayisi < 3) {
        fprintf(stderr, "Yapılandırma hatası: en az 3 iş parçacığı olmalı (şu an %d)\n", y->ip_sayisi);
        hata = 1;
    }
    for (int i = 0; i < y->ip_sayisi; i++) {
        const IpAyar *ip = &y->ip[i];
        if (ip->sure_ms <= 0) {
            fprintf(stderr, "Yapılandırma hatası: %s için süre verilmemiş (örn. %s:10)\n", ip->id, ip->id);
            hata = 1;
        }
        if (ip->tur == TUR_URETICI && ip->cikti < 0) {
            fprintf(stderr, "Yapılandırma hatası: üretici %s hangi tampona üreteceğini belirtmemiş\n", ip->id);
            hata = 1;
        }
        if (ip->tur == TUR_TUKETICI && ip->girdi < 0) {
            fprintf(stderr, "Yapılandırma hatası: tüketici %s hangi tampondan tüketeceğini belirtmemiş\n", ip->id);
            hata = 1;
        }
        if (ip->girdi >= 0 && !y->tampon[ip->girdi].tanimli) {
            fprintf(stderr, "Yapılandırma hatası: %s tanımsız %c tamponunu kullanıyor\n", ip->id, tampon_harfi(ip->girdi));
            hata = 1;
        }
        if (ip->cikti >= 0 && !y->tampon[ip->cikti].tanimli) {
            fprintf(stderr, "Yapılandırma hatası: %s tanımsız %c tamponunu kullanıyor\n", ip->id, tampon_harfi(ip->cikti));
            hata = 1;
        }
        if (ip->girdi >= 0 && ip->girdi == ip->cikti) {
            fprintf(stderr, "Yapılandırma hatası: %s aynı tampondan tüketip aynı tampona üretemez\n", ip->id);
            hata = 1;
        }
    }
    return hata ? -1 : 0;
}

int yapilandirma_oku(const char *dosya_yolu, Yapilandirma *y)
{
    FILE *f = fopen(dosya_yolu, "r");
    if (!f) {
        perror(dosya_yolu);
        return -1;
    }

    memset(y, 0, sizeof(*y));
    char satir[SATIR_UZUNLUK];
    int satir_no = 0, hata = 0;

    while (fgets(satir, sizeof(satir), f)) {
        satir_no++;
        yorumu_sil(satir);
        bosluklari_sil(satir);
        if (satir[0] == '\0')
            continue;                       /* boş satır ya da sadece yorum */
        if (satir_isle(y, satir, satir_no, dosya_yolu) != 0)
            hata = 1;                       /* durmuyorum, bütün hatalar bir seferde görünsün */
    }
    fclose(f);

    if (hata)
        return -1;
    return tutarlilik_kontrolu(y);
}

void yapilandirma_yazdir(const Yapilandirma *y)
{
    log_yaz(LOG_OZET, "Yapılandırma: çalışma süresi %d sn, iç içe kilit modu %s",
            y->calisma_sn, y->ic_ice_kilit ? "AÇIK" : "kapalı");
    for (int t = 0; t < MAKS_TAMPON; t++)
        if (y->tampon[t].tanimli)
            log_yaz(LOG_OZET, "  Tampon %c : kapasite %d", tampon_harfi(t), y->tampon[t].kapasite);
    for (int i = 0; i < y->ip_sayisi; i++) {
        const IpAyar *ip = &y->ip[i];
        if (ip->tur == TUR_URETICI)
            log_yaz(LOG_OZET, "  %-4s üretici : her %d ms'de %c tamponuna üretir",
                    ip->id, ip->sure_ms, tampon_harfi(ip->cikti));
        else if (ip->cikti >= 0)
            log_yaz(LOG_OZET, "  %-4s tüketici: %c'den tüketir, %d ms işler, %c'ye üretir",
                    ip->id, tampon_harfi(ip->girdi), ip->sure_ms, tampon_harfi(ip->cikti));
        else
            log_yaz(LOG_OZET, "  %-4s tüketici: %c'den tüketir, %d ms işler",
                    ip->id, tampon_harfi(ip->girdi), ip->sure_ms);
    }
}
