/*
 * handlers.h - Chu ky cac handler. Chot chung ca nhom, khong doi mot minh.
 *
 * Moi handler ghi toan bo phan hoi vao out (toi da cap byte, moi dong
 * ket thuc bang '\n') va tra ve so byte da ghi.
 *
 * Dispatcher cua A da kiem tra truoc khi goi:
 *   - ten lenh ton tai
 *   - req->argc dung bang so tham so trong bang lenh
 *   - da dang nhap, neu lenh yeu cau (s->user_id >= 0)
 * Handler lo phan con lai: 400 (du lieu), 404, 403, 410, 409, 500.
 */
#ifndef HANDLERS_H
#define HANDLERS_H

#include "protocol.h"

/* --- B: tai khoan --------------------------------------------------- */
int handle_register(Session *s, const Request *req, char *out, size_t cap);
int handle_login(Session *s, const Request *req, char *out, size_t cap);

/* --- B: su kien ----------------------------------------------------- */
int handle_create_event(Session *s, const Request *req, char *out, size_t cap);
int handle_list_events(Session *s, const Request *req, char *out, size_t cap);
int handle_list_my_events(Session *s, const Request *req, char *out, size_t cap);
int handle_event_detail(Session *s, const Request *req, char *out, size_t cap);

/* --- B: yeu cau tham gia -------------------------------------------- */
int handle_request_join(Session *s, const Request *req, char *out, size_t cap);
int handle_list_requests(Session *s, const Request *req, char *out, size_t cap);
int handle_accept_request(Session *s, const Request *req, char *out, size_t cap);

/* --- C: loi moi ------------------------------------------------------ */
int handle_invite(Session *s, const Request *req, char *out, size_t cap);
int handle_list_invites(Session *s, const Request *req, char *out, size_t cap);
int handle_accept_invite(Session *s, const Request *req, char *out, size_t cap);
int handle_decline_invite(Session *s, const Request *req, char *out, size_t cap);

/* --- A: dispatcher --------------------------------------------------- */
/*
 * Tach dong thanh lenh roi goi dung handler. Sua doi line tai cho.
 * Luon ghi it nhat mot dong phan hoi vao out va tra ve do dai.
 */
int dispatch(Session *s, char *line, char *out, size_t cap);

#endif /* HANDLERS_H */
