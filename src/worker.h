/*
 * worker.h
 *
 * Üretici ve tüketici thread'lerinin başlangıç fonksiyonları.
 * İkisini de main.c'de pthread_create'e veriyorum, parametre olarak IsParcacigi* alıyorlar.
 */
#ifndef WORKER_H
#define WORKER_H

/* producer.c: belli aralıklarla sayı üretip tampona ekliyor */
void *uretici_calis(void *arg);

/* consumer.c: tampondan öğe alıp işliyor, ayarlıysa başka tampona aktarıyor */
void *tuketici_calis(void *arg);

#endif /* WORKER_H */
