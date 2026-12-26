/*
 * main.c
 *
 * Çok thread'li üretici-tüketici sistemi, programın başladığı yer.
 *
 * Kullanım:
 *   ./bin/uretici_tuketici <config_dosyasi> [seçenekler]
 *
 * Seçenekler:
 *   -v <0|1|2>   log seviyesi (0: özet, 1: + üret/tüket, 2: + kilit olayları), varsayılan 2
 *   -l <dosya>   ayrıntılı logu dosyaya yaz (özet ve kilitlenmeler yine terminalde de çıkar)
 *   -d <sn>      seviye 1-2 olayları sadece ilk <sn> saniye logla (0 = hepsi)
 *   -c <dosya>   sondaki metrikleri CSV dosyasına bir satır olarak ekle
 *   -e <ad>      CSV satırındaki deney adı
 *   -i <ms>      izleyici kaç ms'de bir kontrol etsin (varsayılan 50)
 *   -s <sn>      kaç saniyede bir durum satırı yazılsın (varsayılan 5)
 *
 * Programın akışı:
 *   1. Config dosyasını oku ve kontrol et
 *   2. Tamponları oluştur, statik kilitlenme analizini yap
 *   3. Üretici, tüketici ve izleyici thread'lerini başlat
 *   4. t saniye bekle (arada durum satırı yaz)
 *   5. durdur bayrağını 1 yap, bütün thread'lerin bitmesini bekle (join)
 *   6. Raporu yaz, belleği geri ver
 */
#include "buffer.h"
#include "config.h"
#include "deadlock.h"
#include "metrics.h"
#include "system.h"
#include "worker.h"
#include "common/utils.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static void kullanim(const char *prog)
{
    fprintf(stderr,
            "Kullanım: %s <yapilandirma_dosyasi> [-v 0|1|2] [-l log_dosyasi] [-d ayrinti_sn]\n"
            "                [-c ozet.csv] [-e deney_adi] [-i izleme_ms] [-s durum_sn]\n",
            prog);
}

/* Config'e göre tamponları ve thread kayıtlarını hazırlıyor. */
static int sistem_hazirla(Sistem *sis)
{
    pthread_mutex_init(&sis->graf_kilidi, NULL);
    atomic_init(&sis->durdur, 0);
    atomic_init(&sis->oge_sayaci, 0);
    atomic_init(&sis->kilitlenme_sayisi, 0);
    atomic_init(&sis->kilitlenme_cozum_ns, 0);

    for (int t = 0; t < MAKS_TAMPON; t++) {
        sis->tampon[t].dizi = NULL;
        if (sis->ayar.tampon[t].tanimli && tampon_olustur(&sis->tampon[t], t, sis->ayar.tampon[t].kapasite) != 0) {
            fprintf(stderr, "Bellek ayrılamadı (tampon %c)\n", tampon_harfi(t));
            return -1;
        }
    }

    sis->ip_sayisi = sis->ayar.ip_sayisi;
    unsigned int tohum = (unsigned int)time(NULL);
    for (int i = 0; i < sis->ip_sayisi; i++) {
        IsParcacigi *ip = &sis->ip[i];
        memset(ip, 0, sizeof(*ip));
        ip->indeks = i;
        ip->ayar = sis->ayar.ip[i];
        ip->sis = sis;
        ip->rastgele = tohum ^ (unsigned int)(i * 7919);
        ip->durum = DURUM_CALISIYOR;
        ip->bekledigi = -1;
        ip->bekleme_baslangic_ns = simdi_ns();
        atomic_init(&ip->iptal, 0);
        atomic_init(&ip->uretilen, 0);
        atomic_init(&ip->tuketilen, 0);
        atomic_init(&ip->atilan, 0);
        atomic_init(&ip->geri_alma, 0);
        atomic_init(&ip->kilit_alma, 0);
        atomic_init(&ip->cekisme, 0);
        atomic_init(&ip->kilit_bekleme_ns, 0);
        atomic_init(&ip->dolu_bekleme_ns, 0);
        atomic_init(&ip->bos_bekleme_ns, 0);
    }
    return 0;
}

int main(int argc, char *argv[])
{
    if (argc < 2) {
        kullanim(argv[0]);
        return 1;
    }

    const char *yapilandirma_yolu = argv[1];
    int seviye = LOG_KILIT, ayrinti_sn = 0, izleme_ms = 50, durum_sn = 5;
    const char *log_yolu = NULL, *csv_yolu = NULL, *deney_adi = NULL;

    /* İlk argüman config dosyası olduğu için getopt'u 2. argümandan başlatıyorum */
    optind = 2;
    int opt;
    while ((opt = getopt(argc, argv, "v:l:d:c:e:i:s:")) != -1) {
        switch (opt) {
        case 'v': seviye = atoi(optarg); break;
        case 'l': log_yolu = optarg; break;
        case 'd': ayrinti_sn = atoi(optarg); break;
        case 'c': csv_yolu = optarg; break;
        case 'e': deney_adi = optarg; break;
        case 'i': izleme_ms = atoi(optarg); break;
        case 's': durum_sn = atoi(optarg); break;
        default:
            kullanim(argv[0]);
            return 1;
        }
    }
    if (izleme_ms < 10)
        izleme_ms = 10;
    if (durum_sn < 1)
        durum_sn = 1;

    zaman_baslat();

    FILE *log_dosyasi = NULL;
    if (log_yolu) {
        log_dosyasi = fopen(log_yolu, "w");
        if (!log_dosyasi) {
            perror(log_yolu);
            return 1;
        }
    }
    log_ayarla(log_dosyasi, seviye, ayrinti_sn);

    /* Sistem yapısı büyük (64 thread + 26 tampon), stack'e sığmayabilir diye heap'te ayırdım */
    Sistem *sis = calloc(1, sizeof(Sistem));
    if (!sis) {
        fprintf(stderr, "Bellek ayrılamadı\n");
        return 1;
    }

    /* 1. Config dosyası */
    if (yapilandirma_oku(yapilandirma_yolu, &sis->ayar) != 0) {
        fprintf(stderr, "Yapılandırma dosyası okunamadı: %s\n", yapilandirma_yolu);
        free(sis);
        log_kapat();
        return 1;
    }
    sis->izleme_ms = izleme_ms;

    log_yaz(LOG_OZET, "Üretici-tüketici sistemi başlıyor: %s%s%s", yapilandirma_yolu,
            deney_adi ? " / " : "", deney_adi ? deney_adi : "");
    yapilandirma_yazdir(&sis->ayar);

    /* 2. Hazırlık ve statik analiz */
    if (sistem_hazirla(sis) != 0) {
        free(sis);
        log_kapat();
        return 1;
    }
    statik_analiz(sis);
    log_yaz(LOG_OZET, "--- Çalışma başladı (%d sn) ---", sis->ayar.calisma_sn);

    /* 3. Thread'leri başlatıyorum. Türüne göre üretici ya da tüketici fonksiyonunu veriyorum. */
    long long baslangic = simdi_ns();
    int olusan = 0;
    for (int i = 0; i < sis->ip_sayisi; i++) {
        IsParcacigi *ip = &sis->ip[i];
        void *(*fonk)(void *) = ip->ayar.tur == TUR_URETICI ? uretici_calis : tuketici_calis;
        if (pthread_create(&ip->tid, NULL, fonk, ip) != 0) {
            fprintf(stderr, "%s oluşturulamadı\n", ip->ayar.id);
            atomic_store(&sis->durdur, 1);
            break;
        }
        olusan++;
    }
    int izleyici_var = pthread_create(&sis->izleyici, NULL, kilitlenme_izleyici, sis) == 0;

    /* 4. t saniye boyunca bekliyorum, durum_sn'de bir durum satırı yazıyorum */
    long long bitis = baslangic + (long long)sis->ayar.calisma_sn * 1000000000LL;
    long long sonraki_durum = baslangic + (long long)durum_sn * 1000000000LL;
    while (!atomic_load(&sis->durdur) && simdi_ns() < bitis) {
        ms_uyu(50);
        if (simdi_ns() >= sonraki_durum && simdi_ns() < bitis) {
            durum_satiri_yaz(sis);
            sonraki_durum += (long long)durum_sn * 1000000000LL;
        }
    }

    /* 5. Durdurup bütün thread'leri bekliyorum (düzgün kapanma) */
    log_yaz(LOG_OZET, "--- Süre doldu, iş parçacıkları durduruluyor ---");
    atomic_store(&sis->durdur, 1);
    for (int t = 0; t < MAKS_TAMPON; t++) {
        if (!sis->tampon[t].dizi)
            continue;
        pthread_cond_broadcast(&sis->tampon[t].dolu_degil);  /* beklemede kalan varsa hemen uyansın */
        pthread_cond_broadcast(&sis->tampon[t].bos_degil);
    }
    double gercek_sn = (simdi_ns() - baslangic) / 1e9;
    for (int i = 0; i < olusan; i++)
        pthread_join(sis->ip[i].tid, NULL);
    if (izleyici_var)
        pthread_join(sis->izleyici, NULL);
    log_yaz(LOG_OZET, "Tüm iş parçacıkları sonlandı");

    /* 6. Rapor ve temizlik */
    rapor_yaz(sis, gercek_sn, csv_yolu, deney_adi);

    for (int t = 0; t < MAKS_TAMPON; t++)
        tampon_yok_et(&sis->tampon[t]);
    pthread_mutex_destroy(&sis->graf_kilidi);
    free(sis);
    log_kapat();
    return 0;
}
