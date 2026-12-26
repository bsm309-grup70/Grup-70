/*
 * deadlock.c
 *
 * Statik analiz ve kilitlenme izleyicisi. Genel fikri deadlock.h'nin başında yazdım.
 */
#include "deadlock.h"
#include "common/utils.h"

#include <stdio.h>
#include <string.h>

/* Bir thread bu kadar ms'den uzun beklerse "BLOKE" diye logluyorum */
#define BLOKE_ESIK_MS 500

/* İlk 5 kilitlenmeyi ayrıntılı yazıyorum, sonrakileri tek satır.
 * Deney 3'te yüzlerce kilitlenme olunca terminal okunmaz hale geliyordu. */
#define AYRINTILI_KILITLENME 5

/* ---------------- 1) Statik analiz ---------------- */

/* Yönlü grafikte (en fazla 26 düğüm) DFS ile döngü arıyorum.
 * renk: 0 = gidilmedi, 1 = şu an yolun üstünde, 2 = bitti.
 * 1 renkli bir düğüme tekrar gelirsem döngü var demektir, yolu 'yol'a yazıyorum. */
static int dongu_dfs(int u, int kenar[MAKS_TAMPON][MAKS_TAMPON], int renk[], int ebeveyn[], char *yol, size_t yol_uz)
{
    renk[u] = 1;
    for (int v = 0; v < MAKS_TAMPON; v++) {
        if (!kenar[u][v])
            continue;
        if (renk[v] == 1) {                         /* geri kenar, döngü buldum */
            int dizi[MAKS_TAMPON + 1], n = 0;
            for (int x = u; x != v && n < MAKS_TAMPON; x = ebeveyn[x])
                dizi[n++] = x;
            dizi[n++] = v;
            size_t k = 0;
            for (int i = n - 1; i >= 0 && k + 6 < yol_uz; i--)
                k += (size_t)snprintf(yol + k, yol_uz - k, "%c -> ", tampon_harfi(dizi[i]));
            snprintf(yol + k, yol_uz - k, "%c", tampon_harfi(v));
            return 1;
        }
        if (renk[v] == 0) {
            ebeveyn[v] = u;
            if (dongu_dfs(v, kenar, renk, ebeveyn, yol, yol_uz))
                return 1;
        }
    }
    renk[u] = 2;
    return 0;
}

static int dongu_bul(int kenar[MAKS_TAMPON][MAKS_TAMPON], char *yol, size_t yol_uz)
{
    int renk[MAKS_TAMPON] = {0}, ebeveyn[MAKS_TAMPON];
    for (int u = 0; u < MAKS_TAMPON; u++)
        if (renk[u] == 0 && dongu_dfs(u, kenar, renk, ebeveyn, yol, yol_uz))
            return 1;
    return 0;
}

void statik_analiz(const Sistem *sis)
{
    const Yapilandirma *y = &sis->ayar;
    int bagimlilik[MAKS_TAMPON][MAKS_TAMPON] = {{0}};
    int cikis_var[MAKS_TAMPON] = {0};       /* bu tampondan alıp başka yere koymayan (son) tüketici var mı */
    int ureticisi_var[MAKS_TAMPON] = {0}, tuketicisi_var[MAKS_TAMPON] = {0};

    for (int i = 0; i < y->ip_sayisi; i++) {
        const IpAyar *a = &y->ip[i];
        if (a->cikti >= 0)
            ureticisi_var[a->cikti] = 1;
        if (a->girdi >= 0) {
            tuketicisi_var[a->girdi] = 1;
            if (a->cikti >= 0)
                bagimlilik[a->girdi][a->cikti] = 1;
            else
                cikis_var[a->girdi] = 1;
        }
    }

    log_yaz(LOG_OZET, "--- Statik analiz ---");
    for (int t = 0; t < MAKS_TAMPON; t++) {
        if (!y->tampon[t].tanimli)
            continue;
        if (!ureticisi_var[t])
            log_yaz(LOG_OZET, "Uyarı: %c tamponuna üreten yok; tüketicileri sürekli bekleyecek", tampon_harfi(t));
        if (!tuketicisi_var[t])
            log_yaz(LOG_OZET, "Uyarı: %c tamponundan tüketen yok; dolunca üreticileri bloke olacak", tampon_harfi(t));
    }

    char yol[256];
    if (dongu_bul(bagimlilik, yol, sizeof(yol))) {
        log_yaz(LOG_OZET, "Döngüsel bağımlılık bulundu: %s", yol);
        int cikislar = 0;
        for (int t = 0; t < MAKS_TAMPON; t++)
            cikislar += cikis_var[t];
        if (cikislar)
            log_yaz(LOG_OZET, "  Döngüden çıkış yapan (yalnızca tüketen) tüketici var; tamponlar boşaltılabildiği "
                              "sürece kalıcı kilitlenme beklenmez, ama tıkanma olabilir");
        else
            log_yaz(LOG_OZET, "  Döngüden çıkış yok: tüm tamponlar dolarsa kalıcı kilitlenme olur");
    } else {
        log_yaz(LOG_OZET, "Tampon bağımlılık grafiğinde döngü yok");
    }

    if (y->ic_ice_kilit) {
        int sira[MAKS_TAMPON][MAKS_TAMPON] = {{0}};
        for (int i = 0; i < y->ip_sayisi; i++)
            if (y->ip[i].girdi >= 0 && y->ip[i].cikti >= 0)
                sira[y->ip[i].girdi][y->ip[i].cikti] = 1;   /* girdiyi tutarken çıktıyı istiyor */
        if (dongu_bul(sira, yol, sizeof(yol)))
            log_yaz(LOG_OZET, "İç içe kilit modu: kilitler zıt sırada alınıyor (%s). "
                              "Döngüsel bekleme, yani kilitlenme mümkün", yol);
        else
            log_yaz(LOG_OZET, "İç içe kilit modu: kilit sırası tutarlı, kilit kaynaklı kilitlenme beklenmez");
    }
}

/* ---------------- 2) Çalışırken izleme ---------------- */

/* İzleyicinin bir anda okuduğu bilgiler. Kilidi kısa tutmak için önce kopyalayıp sonra inceliyorum. */
typedef struct {
    IpDurumu durum[MAKS_IP];
    int bekledigi[MAKS_IP];
    unsigned int tutulan[MAKS_IP];
    double bekleme_ms[MAKS_IP];
    int sahip[MAKS_TAMPON];
    int adet[MAKS_TAMPON];
} Goruntu;

static void goruntu_al(Sistem *sis, Goruntu *g)
{
    long long simdi = simdi_ns();
    pthread_mutex_lock(&sis->graf_kilidi);
    for (int i = 0; i < sis->ip_sayisi; i++) {
        IsParcacigi *ip = &sis->ip[i];
        g->durum[i] = ip->durum;
        g->bekledigi[i] = ip->bekledigi;
        g->tutulan[i] = ip->tutulan;
        g->bekleme_ms[i] = (simdi - ip->bekleme_baslangic_ns) / 1e6;
    }
    for (int t = 0; t < MAKS_TAMPON; t++) {
        g->sahip[t] = sis->tampon[t].dizi ? sis->tampon[t].sahip : -1;
        g->adet[t] = sis->tampon[t].dizi ? atomic_load(&sis->tampon[t].adet) : 0;
    }
    pthread_mutex_unlock(&sis->graf_kilidi);
}

static int bekliyor_mu(IpDurumu d)
{
    return d == DURUM_KILIT_BEKLIYOR || d == DURUM_DOLU_BEKLIYOR || d == DURUM_BOS_BEKLIYOR;
}

/*
 * Graf indirgeme. Kilitlenmiş thread sayısını döndürüyor, kilitli[i] = 1 olanlar gruptadır.
 * Bir thread şu durumlarda "ilerleyebilir" sayılıyor:
 *   - hiçbir şey beklemiyorsa (çalışıyor, uyuyor ya da bitmiş),
 *   - beklediği kilidin sahibi yoksa ya da sahibi ilerleyebiliyorsa,
 *   - tampon bekliyorsa: yer/öğe gelebiliyorsa (şu an var ya da getirecek biri ilerleyebiliyorsa)
 *     VE tamponun mutex'ini tutan yoksa ya da o da ilerleyebiliyorsa.
 * Değişiklik kalmayana kadar döngüyü tekrar ediyorum.
 */
static int indirge(const Sistem *sis, const Goruntu *g, int kilitli[])
{
    int n = sis->ip_sayisi;
    int ilerler[MAKS_IP];

    for (int i = 0; i < n; i++)
        ilerler[i] = !bekliyor_mu(g->durum[i]);

    int degisti = 1;
    while (degisti) {
        degisti = 0;
        for (int i = 0; i < n; i++) {
            if (ilerler[i])
                continue;
            int t = g->bekledigi[i], ok = 0;
            if (t < 0) {
                ok = 1;
            } else if (g->durum[i] == DURUM_KILIT_BEKLIYOR) {
                int s = g->sahip[t];
                ok = (s < 0 || s == i || ilerler[s]);
            } else {
                /*
                 * Tampon bekleyen thread'in devam etmesi için İKİ şey lazım:
                 *   (a) yer/öğe gelmesi (şu an var ya da getirecek biri ilerleyebiliyor)
                 *   (b) tamponun mutex'ini geri alabilmesi (cond_timedwait dönerken mutex'i
                 *       tekrar alıyor; mutex'i tutan kilitlenmişse bu da ilerleyemez)
                 * İlk yazdığımda (b)'yi kontrol etmiyordum, bazı kilitlenmeleri kaçırıyordu.
                 */
                int dolu = (g->durum[i] == DURUM_DOLU_BEKLIYOR);
                int kosul = dolu ? (g->adet[t] < sis->tampon[t].kapasite) : (g->adet[t] > 0);
                for (int j = 0; j < n && !kosul; j++) {
                    if (j == i || !ilerler[j])
                        continue;
                    if (dolu && sis->ip[j].ayar.girdi == t)
                        kosul = 1;                      /* bir tüketici yer açabilir */
                    if (!dolu && sis->ip[j].ayar.cikti == t)
                        kosul = 1;                      /* bir üretici öğe koyabilir */
                }
                int s = g->sahip[t];
                int mutex = (s < 0 || s == i || ilerler[s]);
                ok = kosul && mutex;
            }
            if (ok) {
                ilerler[i] = 1;
                degisti = 1;
            }
        }
    }

    int sayi = 0;
    for (int i = 0; i < n; i++) {
        kilitli[i] = !ilerler[i];
        sayi += kilitli[i];
    }
    return sayi;
}

/* Tutulan kilitleri "A,B" şeklinde yazıya çeviriyor */
static void kilit_listesi(unsigned int maske, char *buf, size_t uz)
{
    size_t k = 0;
    buf[0] = '\0';
    for (int t = 0; t < MAKS_TAMPON; t++)
        if (maske & (1u << t))
            k += (size_t)snprintf(buf + k, uz - k, "%s%c", k ? "," : "", tampon_harfi(t));
    if (k == 0)
        snprintf(buf, uz, "-");
}

/*
 * Kilitlenmiş grubun içinde "kim kimi bekliyor" oklarını takip edip bir döngü buluyorum
 * ve "C1 -(B kilidi)-> C2 -(A kilidi)-> C1" şeklinde 'yol'a yazıyorum.
 */
static void dongu_bul_yaz(const Sistem *sis, const Goruntu *g, const int kilitli[], char *yol, size_t yol_uz)
{
    int n = sis->ip_sayisi;
    int sira[MAKS_IP], ziyaret[MAKS_IP];
    memset(ziyaret, -1, sizeof(ziyaret));

    for (int bas = 0; bas < n; bas++) {
        if (!kilitli[bas])
            continue;
        int u = bas, k = 0;
        memset(ziyaret, -1, sizeof(ziyaret));
        while (u >= 0 && ziyaret[u] < 0) {
            ziyaret[u] = k;
            sira[k++] = u;
            /* u'nun beklediği ve grupta olan bir thread seçiyorum */
            int t = g->bekledigi[u], sonraki = -1;
            if (t >= 0 && g->durum[u] == DURUM_KILIT_BEKLIYOR) {
                int s = g->sahip[t];
                if (s >= 0 && kilitli[s])
                    sonraki = s;
            } else if (t >= 0) {
                int s = g->sahip[t];
                if (s >= 0 && s != u && kilitli[s])
                    sonraki = s;                        /* önce mutex'i tutana bakıyorum (dönüşte o kilit lazım) */
                for (int j = 0; j < n && sonraki < 0; j++) {
                    if (j == u || !kilitli[j])
                        continue;
                    if (g->durum[u] == DURUM_DOLU_BEKLIYOR && sis->ip[j].ayar.girdi == t)
                        sonraki = j;
                    if (g->durum[u] == DURUM_BOS_BEKLIYOR && sis->ip[j].ayar.cikti == t)
                        sonraki = j;
                }
            }
            u = sonraki;
        }
        if (u >= 0) {                               /* tekrar u'ya geldim: döngü sira[ziyaret[u]] ... sira[k-1] -> u */
            size_t p = 0;
            for (int i = ziyaret[u]; i < k; i++) {
                int x = sira[i], t = g->bekledigi[x];
                const char *tur = g->durum[x] == DURUM_KILIT_BEKLIYOR ? "kilidi"
                                : g->durum[x] == DURUM_DOLU_BEKLIYOR  ? "yeri" : "öğesi";
                if (p < yol_uz)
                    p += (size_t)snprintf(yol + p, yol_uz - p, "%s -(%c %s)-> ",
                                          sis->ip[x].ayar.id, tampon_harfi(t), tur);
            }
            if (p < yol_uz)
                snprintf(yol + p, yol_uz - p, "%s", sis->ip[u].ayar.id);
            return;
        }
    }
    snprintf(yol, yol_uz, "küme içinde, tampon beklemeleri üzerinden");
}

/*
 * Kurban seçimi: döngüyü en az zararla kıracak thread'i arıyorum.
 *   1. öncelik: kilit bekleyen VE başka bir kilit tutan (iptal edilince kilidini bırakır)
 *   2. öncelik: tampon bekleyen ve kilit tutan
 *   3. öncelik: gruptaki herhangi biri
 * Puanlar eşitse en az iş yapmış olanı seçiyorum, kaybı en az o olur.
 */
static int kurban_sec(Sistem *sis, const Goruntu *g, const int kilitli[])
{
    int en_iyi = -1, en_iyi_puan = -1;
    long en_iyi_is = 0;
    for (int i = 0; i < sis->ip_sayisi; i++) {
        if (!kilitli[i])
            continue;
        int puan = 0;
        if (g->tutulan[i] && g->durum[i] == DURUM_KILIT_BEKLIYOR)
            puan = 3;
        else if (g->tutulan[i])
            puan = 2;
        else if (sis->ip[i].ayar.tur == TUR_TUKETICI)
            puan = 1;
        long is = atomic_load(&sis->ip[i].tuketilen) + atomic_load(&sis->ip[i].uretilen);
        if (puan > en_iyi_puan || (puan == en_iyi_puan && is < en_iyi_is)) {
            en_iyi = i;
            en_iyi_puan = puan;
            en_iyi_is = is;
        }
    }
    return en_iyi;
}

void *kilitlenme_izleyici(void *arg)
{
    Sistem *sis = (Sistem *)arg;
    Goruntu g;
    int kilitli[MAKS_IP], onceki[MAKS_IP];
    int onceki_var = 0;
    int kurban = -1;                    /* iptal ettiğim ama henüz toparlanmamış kurban */
    long long kurban_zamani = 0;

    log_yaz(LOG_OLAY, "Kilitlenme izleyicisi başladı (periyot %d ms)", sis->izleme_ms);

    while (!atomic_load(&sis->durdur)) {
        ms_uyu(sis->izleme_ms);
        if (atomic_load(&sis->durdur))
            break;

        goruntu_al(sis, &g);

        /* Uzun süre bloke kalan thread'leri (her bekleme için bir kez) logluyorum */
        for (int i = 0; i < sis->ip_sayisi; i++) {
            if (!bekliyor_mu(g.durum[i]) || g.bekleme_ms[i] < BLOKE_ESIK_MS)
                continue;
            pthread_mutex_lock(&sis->graf_kilidi);
            int yeni = !sis->ip[i].bloke_bildirildi && bekliyor_mu(sis->ip[i].durum);
            sis->ip[i].bloke_bildirildi = 1;
            pthread_mutex_unlock(&sis->graf_kilidi);
            if (yeni) {
                int t = g.bekledigi[i];
                log_yaz(LOG_OLAY, "BLOKE: %s %.0f ms'dir %c %s bekliyor", sis->ip[i].ayar.id, g.bekleme_ms[i],
                        tampon_harfi(t), g.durum[i] == DURUM_KILIT_BEKLIYOR ? "kilidini"
                        : g.durum[i] == DURUM_DOLU_BEKLIYOR ? "tamponunda yer" : "tamponunda öğe");
            }
        }

        /* Önceki kurban daha toparlanmadıysa yeni karar vermiyorum */
        if (kurban >= 0) {
            if (atomic_load(&sis->ip[kurban].iptal) && simdi_ns() - kurban_zamani < 1000000000LL)
                continue;
            atomic_store(&sis->ip[kurban].iptal, 0);   /* 1 sn içinde tepki vermediyse bayrağı geri alıyorum */
            kurban = -1;
            onceki_var = 0;
        }

        int sayi = indirge(sis, &g, kilitli);
        if (sayi == 0) {
            onceki_var = 0;
            continue;
        }

        /* Anlık beklemeleri kilitlenme sanmamak için aynı grubu iki kontrol üst üste görmem gerekiyor */
        if (!onceki_var || memcmp(kilitli, onceki, sizeof(int) * (size_t)sis->ip_sayisi) != 0) {
            memcpy(onceki, kilitli, sizeof(int) * (size_t)sis->ip_sayisi);
            onceki_var = 1;
            continue;
        }

        /* Buraya geldiysem kilitlenme kesin */
        int no = atomic_fetch_add(&sis->kilitlenme_sayisi, 1) + 1;
        /*
         * Kilitlenme, gruptaki son thread beklemeye başladığında oluşmuş oluyor. O yüzden
         * gruptaki en kısa bekleme süresi "oluşmasından tespitine kadar geçen süre" oluyor.
         * En uzun bekleme ise gruptaki birinin (genelde bir üreticinin) ne kadar süredir aç kaldığını gösteriyor.
         */
        double en_uzun = 0, en_kisa = 1e18;
        for (int i = 0; i < sis->ip_sayisi; i++) {
            if (!kilitli[i])
                continue;
            if (g.bekleme_ms[i] > en_uzun)
                en_uzun = g.bekleme_ms[i];
            if (g.bekleme_ms[i] < en_kisa)
                en_kisa = g.bekleme_ms[i];
        }
        atomic_fetch_add(&sis->kilitlenme_cozum_ns, (long long)(en_kisa * 1e6));

        char dongu[512];
        dongu_bul_yaz(sis, &g, kilitli, dongu, sizeof(dongu));
        kurban = kurban_sec(sis, &g, kilitli);

        if (no <= AYRINTILI_KILITLENME) {
            /* İlk kilitlenmeleri bütün ayrıntısıyla yazıyorum */
            log_yaz(LOG_OZET, "!!! KİLİTLENME #%d tespit edildi: %d iş parçacığı ilerleyemiyor "
                              "(oluşalı ~%.0f ms, en uzun bekleyen %.0f ms)", no, sayi, en_kisa, en_uzun);
            for (int i = 0; i < sis->ip_sayisi; i++) {
                if (!kilitli[i])
                    continue;
                char tutulan[64];
                kilit_listesi(g.tutulan[i], tutulan, sizeof(tutulan));
                int t = g.bekledigi[i];
                if (g.durum[i] == DURUM_KILIT_BEKLIYOR)
                    log_yaz(LOG_OZET, "  %-4s tutuyor: %-5s bekliyor: %c kilidi (sahibi %s)", sis->ip[i].ayar.id, tutulan,
                            tampon_harfi(t), g.sahip[t] >= 0 ? sis->ip[g.sahip[t]].ayar.id : "-");
                else
                    log_yaz(LOG_OZET, "  %-4s tutuyor: %-5s bekliyor: %c tamponunda %s", sis->ip[i].ayar.id, tutulan,
                            tampon_harfi(t), g.durum[i] == DURUM_DOLU_BEKLIYOR ? "yer" : "öğe");
            }
            log_yaz(LOG_OZET, "  Döngüsel bekleme: %s", dongu);
            if (kurban >= 0)
                log_yaz(LOG_OZET, "  Çözüm: %s kurban seçildi; %s", sis->ip[kurban].ayar.id,
                        g.tutulan[kurban] ? "işini geri alıp kilitlerini bırakacak"
                                          : "elindeki öğeyi bırakıp döngüsel beklemeyi kıracak");
        } else {
            /* Sonrakiler tek satır, terminal okunabilir kalsın */
            log_yaz(LOG_OZET, "!!! KİLİTLENME #%d: %s | %d iş parçacığı, oluşalı ~%.0f ms | kurban %s", no, dongu,
                    sayi, en_kisa, kurban >= 0 ? sis->ip[kurban].ayar.id : "-");
        }

        if (kurban >= 0) {
            atomic_store(&sis->ip[kurban].iptal, 1);
            kurban_zamani = simdi_ns();
        }
        onceki_var = 0;
    }

    log_yaz(LOG_OLAY, "Kilitlenme izleyicisi sonlandı");
    return NULL;
}
