# Makefile - Üretici-Tüketici sistemi
#
#   make            -> derler, bin/uretici_tuketici oluşur
#   make calistir   -> ödevdeki örnek config ile 20 sn çalıştırır
#   make deneyler   -> 5 deneyi (her biri 60 sn) sırayla çalıştırır,
#                      çıktılar ciktilar/ klasörüne kaydedilir (yaklaşık 5 dk)
#   make deney3     -> tek bir deneyi çalıştırır (deney1 ... deney5)
#   make clean      -> derleme çıktılarını siler
CC      = gcc
CFLAGS  = -std=c11 -Wall -Wextra -O2 -pthread -D_POSIX_C_SOURCE=200809L
LDFLAGS = -pthread

SRC_DIR = src
OBJ_DIR = obj
BIN_DIR = bin
HEDEF   = $(BIN_DIR)/uretici_tuketici

KAYNAKLAR = $(wildcard $(SRC_DIR)/*.c) $(wildcard $(SRC_DIR)/common/*.c)
NESNELER  = $(patsubst $(SRC_DIR)/%.c,$(OBJ_DIR)/%.o,$(KAYNAKLAR))

CIKTI_DIR = ciktilar
DENEYLER  = deney1 deney2 deney3 deney4 deney5

.PHONY: all clean calistir deneyler $(DENEYLER)

all: $(HEDEF)

$(HEDEF): $(NESNELER)
	@mkdir -p $(BIN_DIR)
	$(CC) $(NESNELER) -o $@ $(LDFLAGS)

$(OBJ_DIR)/%.o: $(SRC_DIR)/%.c $(wildcard $(SRC_DIR)/*.h) $(wildcard $(SRC_DIR)/common/*.h)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

calistir: $(HEDEF)
	./$(HEDEF) config/ornek.conf -v 2

# Her deneyde: ilk 3 sn'nin ayrıntılı logu dosyaya, terminal çıktısı ayrı dosyaya,
# özet metrikler de ciktilar/ozet.csv'ye ekleniyor.
$(DENEYLER): $(HEDEF)
	@mkdir -p $(CIKTI_DIR)
	./$(HEDEF) config/$@.conf -v 2 -d 3 -l $(CIKTI_DIR)/$@_log.txt -c $(CIKTI_DIR)/ozet.csv -e $@ \
		| tee $(CIKTI_DIR)/$@_terminal.txt

deneyler:
	@rm -f $(CIKTI_DIR)/ozet.csv
	@for d in $(DENEYLER); do $(MAKE) --no-print-directory $$d || exit 1; done

clean:
	rm -rf $(OBJ_DIR) $(BIN_DIR)
