// RFC 6350 / vCard 3.0-4.0 serializer and parser for mavernix-contacts.

#pragma once

#include <QByteArray>
#include <QList>

#include "contacts-api.hpp"

namespace ContactsVCardUtil
{

QByteArray serializeVCard(const ContactsApiUtil::ContactDetail& contact);
QByteArray serializeVCards(const QList<ContactsApiUtil::ContactDetail>& contacts);
QList<ContactsApiUtil::ContactDetail> parseVCards(const QByteArray& raw);

} // namespace ContactsVCardUtil
