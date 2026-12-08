/*
 * session.h - Quan ly phien dang nhap va day thong bao real-time.
 * Nguoi phu trach: A
 *
 * B goi session_login() sau khi kiem tra mat khau dung.
 * B va C goi push_to_user() SAU khi transaction da COMMIT thanh cong.
 */
#ifndef SESSION_H
#define SESSION_H

#include "protocol.h"

/*
 * Gan user_id vao phien hien tai.
 * Tra  0 = thanh cong
 *     -1 = tai khoan dang online o mot ket noi khac (caller tra 411)
 */
int session_login(Session *s, int user_id, const char *username);

/* Xoa thong tin dang nhap khoi phien. An toan khi goi nhieu lan. */
void session_logout(Session *s);

/* 1 neu user_id dang online. */
int session_is_online(int user_id);

/* So ket noi dang mo va so nguoi dang dang nhap. */
int session_count_clients(void);
int session_count_online(void);

/*
 * Day mot dong thong bao toi user_id neu nguoi do dang online.
 * Tham so line KHONG can ky tu '\n' o cuoi, ham tu them.
 * Tra  1 = da dua vao hang doi gui
 *      0 = nguoi do offline, khong lam gi
 *     -1 = loi (hang doi day, ket noi hong)
 */
int push_to_user(int user_id, const char *line);

/* Ban printf cua push_to_user. */
int push_to_userf(int user_id, const char *fmt, ...)
    __attribute__((format(printf, 2, 3)));

#endif /* SESSION_H */
