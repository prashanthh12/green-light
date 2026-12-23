-- The Greenlight career database, migration 009: T6.2 streaming licences
-- (ADR 0012). Independent platforms with subscribers in the markets where they
-- operate, negotiations made of immutable offer revisions, signed rights
-- grants with an explicit scope (markets, languages, dates, exclusivity),
-- payment schedules fixed at signing, and performance reports.
--
-- A grant is a licence for a limited time: the producer keeps ownership. There
-- is no theatrical rights sale here and no state-wise rights selling.
-- The engine checks every overlap before signing; the triggers below refuse an
-- incompatible or altered grant even if a caller forgets to.

CREATE TABLE market_streaming(
  market_id INTEGER PRIMARY KEY REFERENCES market(id),
  adoption_bp INTEGER NOT NULL CHECK(adoption_bp BETWEEN 1 AND 10000), -- share of people subscribing once streaming is mature
  rule_version_id INTEGER NOT NULL REFERENCES rule_version(id)
);

CREATE TABLE platform_profile(
  company_id INTEGER PRIMARY KEY REFERENCES company(id),
  executive TEXT NOT NULL,
  genre1 TEXT NOT NULL REFERENCES genre(code),
  genre2 TEXT NOT NULL REFERENCES genre(code),
  launched_at INTEGER NOT NULL,
  rule_version_id INTEGER NOT NULL REFERENCES rule_version(id),
  CHECK(genre1<>genre2)
);

CREATE TABLE platform_market(
  platform_id INTEGER NOT NULL REFERENCES platform_profile(company_id),
  market_id INTEGER NOT NULL REFERENCES market(id),
  share_bp INTEGER NOT NULL CHECK(share_bp BETWEEN 1 AND 10000), -- of the market's subscribers
  PRIMARY KEY(platform_id,market_id)
) WITHOUT ROWID;
CREATE INDEX platform_market_by_market ON platform_market(market_id,platform_id);

CREATE TABLE platform_subscribers(
  platform_id INTEGER NOT NULL,
  market_id INTEGER NOT NULL,
  at_minute INTEGER NOT NULL,
  subscribers INTEGER NOT NULL CHECK(subscribers>=0),
  PRIMARY KEY(platform_id,market_id,at_minute),
  FOREIGN KEY(platform_id,market_id) REFERENCES platform_market(platform_id,market_id)
) WITHOUT ROWID;

-- A studio shows a finished film to one platform before the public has seen it.
-- The platform learns the studio's own test-screening result, nothing more.
CREATE TABLE license_screening(
  movie_id INTEGER NOT NULL REFERENCES movie(id),
  platform_id INTEGER NOT NULL REFERENCES platform_profile(company_id),
  held_at INTEGER NOT NULL,
  impression INTEGER NOT NULL CHECK(impression BETWEEN 0 AND 10000),
  PRIMARY KEY(movie_id,platform_id)
) WITHOUT ROWID;

CREATE TABLE license_negotiation(
  id INTEGER PRIMARY KEY,
  movie_id INTEGER NOT NULL REFERENCES movie(id),
  platform_id INTEGER NOT NULL REFERENCES platform_profile(company_id),
  producer_id INTEGER NOT NULL REFERENCES company(id),
  kind TEXT NOT NULL CHECK(kind IN('new','renewal')),
  opened_by TEXT NOT NULL CHECK(opened_by IN('producer','platform')),
  opened_at INTEGER NOT NULL,
  mood_bp INTEGER NOT NULL CHECK(mood_bp BETWEEN 5000 AND 15000), -- private: how keen the platform is
  status TEXT NOT NULL CHECK(status IN('open','signed','declined','withdrawn','expired')),
  awaiting TEXT CHECK(awaiting IN('producer','platform')),
  closed_at INTEGER,
  reason TEXT NOT NULL DEFAULT '',
  CHECK((status='open') = (closed_at IS NULL)),
  CHECK((status='open') = (awaiting IS NOT NULL))
);
CREATE UNIQUE INDEX license_negotiation_one_open ON license_negotiation(movie_id,platform_id) WHERE status='open';
CREATE INDEX license_negotiation_by_producer ON license_negotiation(producer_id,opened_at);
CREATE INDEX license_negotiation_by_movie ON license_negotiation(movie_id,platform_id,opened_at);

CREATE TABLE license_offer(
  id INTEGER PRIMARY KEY,
  negotiation_id INTEGER NOT NULL REFERENCES license_negotiation(id),
  revision INTEGER NOT NULL CHECK(revision>=1),
  from_side TEXT NOT NULL CHECK(from_side IN('producer','platform')),
  is_final INTEGER NOT NULL DEFAULT 0 CHECK(is_final IN(0,1)),
  fee_minor INTEGER NOT NULL CHECK(fee_minor>0),
  currency_code TEXT NOT NULL REFERENCES currency(code), -- the producer's currency
  exclusive INTEGER NOT NULL CHECK(exclusive IN(0,1)),
  starts_at INTEGER NOT NULL,
  months INTEGER NOT NULL CHECK(months BETWEEN 1 AND 120),
  payment_plan TEXT NOT NULL CHECK(payment_plan IN('signing','split','instalments')),
  bonus_bp INTEGER NOT NULL CHECK(bonus_bp BETWEEN 0 AND 10000),
  bonus_target INTEGER NOT NULL DEFAULT 0 CHECK(bonus_target>=0), -- views in the first 12 weeks
  premiere INTEGER NOT NULL DEFAULT 0 CHECK(premiere IN(0,1)),    -- priced as the film's first showing anywhere
  created_at INTEGER NOT NULL,
  expires_at INTEGER NOT NULL CHECK(expires_at>=created_at),
  CHECK((bonus_bp>0) = (bonus_target>0)),
  CHECK(premiere=0 OR exclusive=1),
  UNIQUE(negotiation_id,revision)
);
CREATE TABLE license_offer_market(
  offer_id INTEGER NOT NULL REFERENCES license_offer(id),
  market_id INTEGER NOT NULL REFERENCES market(id),
  PRIMARY KEY(offer_id,market_id)
) WITHOUT ROWID;
CREATE TABLE license_offer_language(
  offer_id INTEGER NOT NULL REFERENCES license_offer(id),
  language_code TEXT NOT NULL REFERENCES language(code),
  PRIMARY KEY(offer_id,language_code)
) WITHOUT ROWID;
CREATE TRIGGER license_offer_immutable BEFORE UPDATE ON license_offer
BEGIN SELECT RAISE(ABORT,'licence offers are immutable; send a new revision'); END;
CREATE TRIGGER license_offer_no_delete BEFORE DELETE ON license_offer
BEGIN SELECT RAISE(ABORT,'licence offers are immutable; send a new revision'); END;

CREATE TABLE rights_grant(
  id INTEGER PRIMARY KEY,
  negotiation_id INTEGER NOT NULL UNIQUE REFERENCES license_negotiation(id),
  offer_id INTEGER NOT NULL UNIQUE REFERENCES license_offer(id),
  movie_id INTEGER NOT NULL REFERENCES movie(id),
  grantor_id INTEGER NOT NULL REFERENCES company(id),
  grantee_id INTEGER NOT NULL REFERENCES platform_profile(company_id),
  rights_kind TEXT NOT NULL CHECK(rights_kind IN('streaming')),
  exclusive INTEGER NOT NULL CHECK(exclusive IN(0,1)),
  premiere INTEGER NOT NULL CHECK(premiere IN(0,1)),     -- no cinema may show the film before starts_at
  starts_at INTEGER NOT NULL,
  ends_at INTEGER NOT NULL,                              -- exclusive end
  signed_at INTEGER NOT NULL,
  currency_code TEXT NOT NULL REFERENCES currency(code), -- the producer's currency
  fee_minor INTEGER NOT NULL CHECK(fee_minor>0),
  platform_currency TEXT NOT NULL REFERENCES currency(code),
  platform_fee_minor INTEGER NOT NULL CHECK(platform_fee_minor>0), -- the same fee, converted once at signing
  payment_plan TEXT NOT NULL CHECK(payment_plan IN('signing','split','instalments')),
  bonus_minor INTEGER NOT NULL DEFAULT 0 CHECK(bonus_minor>=0),
  platform_bonus_minor INTEGER NOT NULL DEFAULT 0 CHECK(platform_bonus_minor>=0),
  bonus_target INTEGER NOT NULL DEFAULT 0 CHECK(bonus_target>=0),
  bonus_state TEXT NOT NULL CHECK(bonus_state IN('none','pending','earned','missed')),
  expected_views INTEGER NOT NULL CHECK(expected_views>=0), -- private: the platform's own forecast for 12 weeks
  state TEXT NOT NULL CHECK(state IN('draft','signed','streaming','expired')),
  agreement_version TEXT NOT NULL,
  rule_version_id INTEGER NOT NULL REFERENCES rule_version(id),
  CHECK(starts_at<ends_at),
  CHECK(grantor_id<>grantee_id),
  CHECK((bonus_state='none') = (bonus_target=0))
);
CREATE INDEX rights_grant_by_movie ON rights_grant(movie_id,starts_at);
CREATE INDEX rights_grant_by_platform ON rights_grant(grantee_id,state);
CREATE INDEX rights_grant_by_grantor ON rights_grant(grantor_id,state);
CREATE INDEX rights_grant_by_state ON rights_grant(state,id);

CREATE TABLE rights_market(
  grant_id INTEGER NOT NULL REFERENCES rights_grant(id),
  market_id INTEGER NOT NULL REFERENCES market(id),
  PRIMARY KEY(grant_id,market_id)
) WITHOUT ROWID;
CREATE TABLE rights_language(
  grant_id INTEGER NOT NULL REFERENCES rights_grant(id),
  language_code TEXT NOT NULL REFERENCES language(code),
  PRIMARY KEY(grant_id,language_code)
) WITHOUT ROWID;

-- A grant is written as a draft with its scope and then signed.
CREATE TRIGGER rights_grant_insert_draft BEFORE INSERT ON rights_grant WHEN NEW.state<>'draft'
BEGIN SELECT RAISE(ABORT,'insert the grant as a draft first'); END;
CREATE TRIGGER rights_grant_needs_scope BEFORE UPDATE OF state ON rights_grant
WHEN OLD.state='draft' AND NEW.state='signed' AND (
  NOT EXISTS(SELECT 1 FROM rights_market WHERE grant_id=OLD.id) OR NOT EXISTS(SELECT 1 FROM rights_language WHERE grant_id=OLD.id))
BEGIN SELECT RAISE(ABORT,'a grant needs at least one market and one language'); END;
CREATE TRIGGER rights_grant_no_overlap BEFORE UPDATE OF state ON rights_grant
WHEN OLD.state='draft' AND NEW.state='signed' AND EXISTS(
  SELECT 1 FROM rights_grant g
  WHERE g.movie_id=NEW.movie_id AND g.id<>NEW.id AND g.state<>'draft' AND g.rights_kind=NEW.rights_kind
    AND g.starts_at<NEW.ends_at AND NEW.starts_at<g.ends_at
    AND (g.exclusive=1 OR NEW.exclusive=1 OR g.grantee_id=NEW.grantee_id)
    AND EXISTS(SELECT 1 FROM rights_market a JOIN rights_market b ON b.market_id=a.market_id WHERE a.grant_id=g.id AND b.grant_id=NEW.id)
    AND EXISTS(SELECT 1 FROM rights_language a JOIN rights_language b ON b.language_code=a.language_code WHERE a.grant_id=g.id AND b.grant_id=NEW.id))
BEGIN SELECT RAISE(ABORT,'overlapping incompatible rights grant'); END;
CREATE TRIGGER rights_grant_states BEFORE UPDATE OF state ON rights_grant
WHEN NEW.state<>OLD.state AND NOT (
  (OLD.state='draft' AND NEW.state='signed') OR (OLD.state='signed' AND NEW.state='streaming') OR (OLD.state='streaming' AND NEW.state='expired'))
BEGIN SELECT RAISE(ABORT,'invalid rights grant state change'); END;
CREATE TRIGGER rights_grant_immutable BEFORE UPDATE ON rights_grant
WHEN OLD.state<>'draft' AND (
  NEW.movie_id<>OLD.movie_id OR NEW.grantor_id<>OLD.grantor_id OR NEW.grantee_id<>OLD.grantee_id OR NEW.exclusive<>OLD.exclusive OR
  NEW.premiere<>OLD.premiere OR NEW.starts_at<>OLD.starts_at OR NEW.ends_at<>OLD.ends_at OR NEW.signed_at<>OLD.signed_at OR NEW.currency_code<>OLD.currency_code OR
  NEW.fee_minor<>OLD.fee_minor OR NEW.platform_currency<>OLD.platform_currency OR NEW.platform_fee_minor<>OLD.platform_fee_minor OR
  NEW.payment_plan<>OLD.payment_plan OR NEW.bonus_minor<>OLD.bonus_minor OR NEW.platform_bonus_minor<>OLD.platform_bonus_minor OR
  NEW.bonus_target<>OLD.bonus_target OR NEW.expected_views<>OLD.expected_views OR NEW.offer_id<>OLD.offer_id OR
  NEW.negotiation_id<>OLD.negotiation_id OR NEW.rights_kind<>OLD.rights_kind OR NEW.agreement_version<>OLD.agreement_version OR
  NEW.rule_version_id<>OLD.rule_version_id OR
  (OLD.bonus_state IN('none','earned','missed') AND NEW.bonus_state<>OLD.bonus_state))
BEGIN SELECT RAISE(ABORT,'signed rights grants are immutable'); END;
CREATE TRIGGER rights_grant_no_delete BEFORE DELETE ON rights_grant WHEN OLD.state<>'draft'
BEGIN SELECT RAISE(ABORT,'signed rights grants are immutable'); END;
CREATE TRIGGER rights_market_frozen_insert BEFORE INSERT ON rights_market
WHEN (SELECT state FROM rights_grant WHERE id=NEW.grant_id)<>'draft'
BEGIN SELECT RAISE(ABORT,'the scope of a signed grant is immutable'); END;
CREATE TRIGGER rights_market_frozen_update BEFORE UPDATE ON rights_market
BEGIN SELECT RAISE(ABORT,'the scope of a signed grant is immutable'); END;
CREATE TRIGGER rights_market_frozen_delete BEFORE DELETE ON rights_market
WHEN (SELECT state FROM rights_grant WHERE id=OLD.grant_id)<>'draft'
BEGIN SELECT RAISE(ABORT,'the scope of a signed grant is immutable'); END;
CREATE TRIGGER rights_language_frozen_insert BEFORE INSERT ON rights_language
WHEN (SELECT state FROM rights_grant WHERE id=NEW.grant_id)<>'draft'
BEGIN SELECT RAISE(ABORT,'the scope of a signed grant is immutable'); END;
CREATE TRIGGER rights_language_frozen_update BEFORE UPDATE ON rights_language
BEGIN SELECT RAISE(ABORT,'the scope of a signed grant is immutable'); END;
CREATE TRIGGER rights_language_frozen_delete BEFORE DELETE ON rights_language
WHEN (SELECT state FROM rights_grant WHERE id=OLD.grant_id)<>'draft'
BEGIN SELECT RAISE(ABORT,'the scope of a signed grant is immutable'); END;

-- Every payment is fixed in both currencies when the licence is signed.
CREATE TABLE license_payment(
  id INTEGER PRIMARY KEY,
  grant_id INTEGER NOT NULL REFERENCES rights_grant(id),
  kind TEXT NOT NULL CHECK(kind IN('fee','bonus')),
  ordinal INTEGER NOT NULL CHECK(ordinal>=1),
  due_at INTEGER NOT NULL,
  amount_minor INTEGER NOT NULL CHECK(amount_minor>0),
  platform_minor INTEGER NOT NULL CHECK(platform_minor>0),
  state TEXT NOT NULL CHECK(state IN('scheduled','paid')),
  paid_at INTEGER,
  source_key TEXT NOT NULL UNIQUE,
  CHECK((state='paid') = (paid_at IS NOT NULL)),
  UNIQUE(grant_id,kind,ordinal)
);
CREATE INDEX license_payment_due ON license_payment(state,due_at);
CREATE TRIGGER license_payment_fixed BEFORE UPDATE ON license_payment
WHEN OLD.state='paid' OR NEW.amount_minor<>OLD.amount_minor OR NEW.platform_minor<>OLD.platform_minor OR NEW.due_at<>OLD.due_at
  OR NEW.grant_id<>OLD.grant_id OR NEW.kind<>OLD.kind
BEGIN SELECT RAISE(ABORT,'licence payments are fixed at signing'); END;
CREATE TRIGGER license_payment_no_delete BEFORE DELETE ON license_payment
BEGIN SELECT RAISE(ABORT,'licence payments are fixed at signing'); END;

-- Running audience of a streaming title in one market.
CREATE TABLE streaming_title(
  grant_id INTEGER NOT NULL REFERENCES rights_grant(id),
  market_id INTEGER NOT NULL REFERENCES market(id),
  awareness INTEGER NOT NULL CHECK(awareness BETWEEN 0 AND 10000),       -- share of subscribers who know it is there
  interest_ppm INTEGER NOT NULL CHECK(interest_ppm BETWEEN 0 AND 1000000), -- of those, how many will watch
  satisfaction INTEGER NOT NULL CHECK(satisfaction BETWEEN 0 AND 10000), -- hidden: drives completion and recommendations
  completion_bp INTEGER NOT NULL CHECK(completion_bp BETWEEN 0 AND 10000),
  views INTEGER NOT NULL DEFAULT 0 CHECK(views>=0),
  viewing_minutes INTEGER NOT NULL DEFAULT 0 CHECK(viewing_minutes>=0),
  completions INTEGER NOT NULL DEFAULT 0 CHECK(completions>=0 AND completions<=views),
  reported_until INTEGER NOT NULL,
  PRIMARY KEY(grant_id,market_id),
  FOREIGN KEY(grant_id,market_id) REFERENCES rights_market(grant_id,market_id)
) WITHOUT ROWID;

CREATE TABLE streaming_report(
  grant_id INTEGER NOT NULL,
  market_id INTEGER NOT NULL,
  period_start INTEGER NOT NULL,
  period_end INTEGER NOT NULL,
  views INTEGER NOT NULL CHECK(views>=0),
  viewing_minutes INTEGER NOT NULL CHECK(viewing_minutes>=0),
  completions INTEGER NOT NULL CHECK(completions>=0),
  CHECK(period_start<period_end),
  CHECK(completions<=views),
  PRIMARY KEY(grant_id,market_id,period_start),
  FOREIGN KEY(grant_id,market_id) REFERENCES streaming_title(grant_id,market_id)
) WITHOUT ROWID;
CREATE INDEX streaming_report_by_period ON streaming_report(period_end,market_id);
CREATE TRIGGER streaming_report_immutable BEFORE UPDATE ON streaming_report
BEGIN SELECT RAISE(ABORT,'streaming reports are immutable'); END;
CREATE TRIGGER streaming_report_no_delete BEFORE DELETE ON streaming_report
BEGIN SELECT RAISE(ABORT,'streaming reports are immutable'); END;
