/*
 * sync.h
 *
 * Mutex ve koşul değişkenlerini doğrudan kullanmak yerine bu fonksiyonları
 * yazdım (wrapper). Hepsi asıl pthread çağrısının yanında şunları da yapıyor:
 *   - "kim hangi kilidi tutuyor, kim neyi bekliyor" bilgisini kaydediyor
 *     (izleyici bekleme grafiğini bu bilgiden kuruyor)
 *   - bekleme sürelerini ve çekişme (contention) sayısını ölçüyor
 *   - olayları logluyor ("C1, A kilidini aldı" gibi)
 *   - sonsuza kadar beklemiyor: BEKLEME_DILIMI_MS'de bir uyanıp kurban seçildim mi,
 *     süre doldu mu diye bakıyor
 */
#ifndef SYNC_H
#define SYNC_H

#include "system.h"

/* Tamponun mutex'ini alır. SONUC_TAMAM / SONUC_IPTAL / SONUC_DURDUR döner. */
int izlenen_kilit_al(IsParcacigi *ip, Tampon *t);

/* Tamponun mutex'ini bırakır. */
void izlenen_kilit_birak(IsParcacigi *ip, Tampon *t);

/*
 * Tamponda yer açılana kadar bekler. Kilit elimdeyken çağırıyorum.
 * Fonksiyon döndüğünde (sonuç ne olursa olsun) kilit yine bende oluyor.
 */
int tampon_yer_bekle(IsParcacigi *ip, Tampon *t);

/* Tampona öğe gelene kadar bekler. Bu da kilit elimdeyken çağrılıyor. */
int tampon_oge_bekle(IsParcacigi *ip, Tampon *t);

/* Thread'in durumunu günceller (izleyici görsün diye, graf_kilidi ile). */
void durum_ayarla(IsParcacigi *ip, IpDurumu durum, int bekledigi);

/* Uyur ama program kapanıyorsa beklemeden döner. */
void kesilebilir_uyu(IsParcacigi *ip, int ms);

#endif /* SYNC_H */
