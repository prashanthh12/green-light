-- The Greenlight career database, migration 010: T6.2 other rights in a film
-- (ADR 0013): television, music, remake and merchandise rights. Independent
-- buyers, talks made of immutable offer revisions, signed grants with an
-- explicit kind, territory or language and dates, guaranteed fees fixed at
-- signing, royalties from immutable statements, television airings, and
-- remake projects.
--
-- These rights are separate from streaming licences (009): their terms differ
-- (one network, a worldwide label, a language, a guarantee with a royalty),
-- and they never conflict with each other or with streaming. Every one of them
-- is exclusive for its time and territory. A grant is a licence for a limited
-- time: the producer keeps ownership. There is no theatrical rights sale and
-- no state-wise rights selling here.

-- ------------------------------------------------------------ widened lists

CREATE TABLE company_role_v2(
  company_id INTEGER NOT NULL REFERENCES company(id),
  role TEXT NOT NULL CHECK(role IN('studio','distributor','exhibitor','ott','technology','television','music','merchandise')),
  PRIMARY KEY(company_id,role)
) WITHOUT ROWID;
INSERT INTO company_role_v2(company_id,role) SELECT company_id,role FROM company_role;
DROP TABLE company_role;
ALTER TABLE company_role_v2 RENAME TO company_role;
CREATE INDEX company_role_by_role ON company_role(role,company_id);

CREATE TABLE audience_snapshot_v3(
  id INTEGER PRIMARY KEY,
  project_id INTEGER NOT NULL REFERENCES project(id),
  market_id INTEGER NOT NULL REFERENCES market(id),
  at_minute INTEGER NOT NULL,
  awareness INTEGER NOT NULL CHECK(awareness BETWEEN 0 AND 10000),
  anticipation INTEGER NOT NULL CHECK(anticipation BETWEEN 0 AND 10000),
  campaign_id INTEGER REFERENCES campaign(id),
  source TEXT NOT NULL CHECK(source IN('announcement','trailer','campaign','festival','soundtrack'))
);
INSERT INTO audience_snapshot_v3(id,project_id,market_id,at_minute,awareness,anticipation,campaign_id,source)
  SELECT id,project_id,market_id,at_minute,awareness,anticipation,campaign_id,source FROM audience_snapshot;
DROP TABLE audience_snapshot;
ALTER TABLE audience_snapshot_v3 RENAME TO audience_snapshot;
CREATE INDEX audience_project_market ON audience_snapshot(project_id,market_id,id);

CREATE TABLE project_plan_v2(
  project_id INTEGER PRIMARY KEY REFERENCES project(id),
  origin_kind TEXT NOT NULL CHECK(origin_kind IN('studio_concept','director_pitch','remake')),
  logline TEXT NOT NULL,
  budget_tier TEXT NOT NULL CHECK(budget_tier IN('micro','low','mid','high','tentpole')),
  production_budget_minor INTEGER NOT NULL CHECK(production_budget_minor>0),
  planned_preproduction_at INTEGER NOT NULL,
  preproduction_days INTEGER NOT NULL CHECK(preproduction_days>0),
  shooting_days INTEGER NOT NULL CHECK(shooting_days>0),
  postproduction_days INTEGER NOT NULL CHECK(postproduction_days>0),
  greenlit_at INTEGER,
  completed_at INTEGER,
  cancelled_at INTEGER,
  suspended_task_id INTEGER REFERENCES production_task(id),
  suspended_reason TEXT,
  pending_cost_minor INTEGER NOT NULL DEFAULT 0 CHECK(pending_cost_minor>=0),
  pending_delay_days INTEGER NOT NULL DEFAULT 0 CHECK(pending_delay_days>=0),
  revisions_requested INTEGER NOT NULL DEFAULT 0 CHECK(revisions_requested BETWEEN 0 AND 3),
  draft_due INTEGER NOT NULL DEFAULT 0 CHECK(draft_due IN(0,1)),
  incidents INTEGER NOT NULL DEFAULT 0 CHECK(incidents>=0),
  contingency_minor INTEGER NOT NULL DEFAULT 0 CHECK(contingency_minor>=0),
  announced_at INTEGER,
  trailer_at INTEGER,
  CHECK((suspended_task_id IS NULL) = (suspended_reason IS NULL))
);
INSERT INTO project_plan_v2(project_id,origin_kind,logline,budget_tier,production_budget_minor,planned_preproduction_at,preproduction_days,shooting_days,
    postproduction_days,greenlit_at,completed_at,cancelled_at,suspended_task_id,suspended_reason,pending_cost_minor,pending_delay_days,revisions_requested,draft_due,
    incidents,contingency_minor,announced_at,trailer_at)
  SELECT project_id,origin_kind,logline,budget_tier,production_budget_minor,planned_preproduction_at,preproduction_days,shooting_days,
    postproduction_days,greenlit_at,completed_at,cancelled_at,suspended_task_id,suspended_reason,pending_cost_minor,pending_delay_days,revisions_requested,draft_due,
    incidents,contingency_minor,announced_at,trailer_at FROM project_plan;
DROP TABLE project_plan;
ALTER TABLE project_plan_v2 RENAME TO project_plan;

-- ------------------------------------------------------------ buyers

-- Television networks, record labels and consumer-goods companies. Remake
-- rights are bought by studios, which need no entry here.
CREATE TABLE ancillary_buyer(
  company_id INTEGER PRIMARY KEY REFERENCES company(id),
  kind TEXT NOT NULL CHECK(kind IN('satellite','music','merchandise')),
  executive TEXT NOT NULL,
  genre1 TEXT NOT NULL REFERENCES genre(code),
  genre2 TEXT NOT NULL REFERENCES genre(code),
  market_id INTEGER REFERENCES market(id), -- a network broadcasts in one market; the others sell everywhere
  strength_bp INTEGER NOT NULL CHECK(strength_bp BETWEEN 1 AND 20000), -- networks: people reached; others: selling power, 10000 is typical
  rule_version_id INTEGER NOT NULL REFERENCES rule_version(id),
  CHECK(genre1<>genre2),
  CHECK((kind='satellite') = (market_id IS NOT NULL))
);
CREATE INDEX ancillary_buyer_by_kind ON ancillary_buyer(kind,market_id,company_id);

-- ------------------------------------------------------------ talks and offers

CREATE TABLE ancillary_talk(
  id INTEGER PRIMARY KEY,
  kind TEXT NOT NULL CHECK(kind IN('satellite','music','remake','merchandise')),
  movie_id INTEGER NOT NULL REFERENCES movie(id),
  seller_id INTEGER NOT NULL REFERENCES company(id),
  buyer_id INTEGER NOT NULL REFERENCES company(id),
  opened_by TEXT NOT NULL CHECK(opened_by IN('seller','buyer')),
  opened_at INTEGER NOT NULL,
  mood_bp INTEGER NOT NULL CHECK(mood_bp BETWEEN 5000 AND 15000), -- private: how keen the buyer is
  status TEXT NOT NULL CHECK(status IN('open','signed','declined','withdrawn','expired')),
  awaiting TEXT CHECK(awaiting IN('seller','buyer')),
  closed_at INTEGER,
  reason TEXT NOT NULL DEFAULT '',
  CHECK(seller_id<>buyer_id),
  CHECK((status='open') = (closed_at IS NULL)),
  CHECK((status='open') = (awaiting IS NOT NULL))
);
CREATE UNIQUE INDEX ancillary_talk_one_open ON ancillary_talk(movie_id,kind,buyer_id) WHERE status='open';
CREATE INDEX ancillary_talk_by_movie ON ancillary_talk(movie_id,kind,opened_at);
CREATE INDEX ancillary_talk_by_seller ON ancillary_talk(seller_id,opened_at);
CREATE INDEX ancillary_talk_by_buyer ON ancillary_talk(buyer_id,opened_at);

CREATE TABLE ancillary_offer(
  id INTEGER PRIMARY KEY,
  talk_id INTEGER NOT NULL REFERENCES ancillary_talk(id),
  revision INTEGER NOT NULL CHECK(revision>=1),
  from_side TEXT NOT NULL CHECK(from_side IN('seller','buyer')),
  is_final INTEGER NOT NULL DEFAULT 0 CHECK(is_final IN(0,1)),
  fee_minor INTEGER NOT NULL CHECK(fee_minor>0),             -- music and merchandise: the guaranteed advance
  currency_code TEXT NOT NULL REFERENCES currency(code),     -- the seller's currency
  royalty_bp INTEGER NOT NULL DEFAULT 0 CHECK(royalty_bp BETWEEN 0 AND 10000), -- of the buyer's receipts
  starts_at INTEGER NOT NULL,                                -- remakes: ignored, the rights start when they are signed
  months INTEGER NOT NULL CHECK(months BETWEEN 1 AND 240),
  language_code TEXT REFERENCES language(code),              -- remakes only
  created_at INTEGER NOT NULL,
  expires_at INTEGER NOT NULL CHECK(expires_at>=created_at),
  UNIQUE(talk_id,revision)
);
CREATE TABLE ancillary_offer_market(
  offer_id INTEGER NOT NULL REFERENCES ancillary_offer(id),
  market_id INTEGER NOT NULL REFERENCES market(id),
  PRIMARY KEY(offer_id,market_id)
) WITHOUT ROWID;
CREATE TRIGGER ancillary_offer_immutable BEFORE UPDATE ON ancillary_offer
BEGIN SELECT RAISE(ABORT,'rights offers are immutable; send a new revision'); END;
CREATE TRIGGER ancillary_offer_no_delete BEFORE DELETE ON ancillary_offer
BEGIN SELECT RAISE(ABORT,'rights offers are immutable; send a new revision'); END;

-- ------------------------------------------------------------ signed rights

CREATE TABLE ancillary_grant(
  id INTEGER PRIMARY KEY,
  talk_id INTEGER NOT NULL UNIQUE REFERENCES ancillary_talk(id),
  offer_id INTEGER NOT NULL UNIQUE REFERENCES ancillary_offer(id),
  movie_id INTEGER NOT NULL REFERENCES movie(id),
  kind TEXT NOT NULL CHECK(kind IN('satellite','music','remake','merchandise')),
  grantor_id INTEGER NOT NULL REFERENCES company(id),
  grantee_id INTEGER NOT NULL REFERENCES company(id),
  language_code TEXT REFERENCES language(code),
  starts_at INTEGER NOT NULL,
  ends_at INTEGER NOT NULL,                                -- exclusive end; for a remake, the last day to greenlight it
  signed_at INTEGER NOT NULL,
  currency_code TEXT NOT NULL REFERENCES currency(code),   -- the seller's currency
  fee_minor INTEGER NOT NULL CHECK(fee_minor>0),
  buyer_currency TEXT NOT NULL REFERENCES currency(code),
  buyer_fee_minor INTEGER NOT NULL CHECK(buyer_fee_minor>0), -- the same fee, converted once at signing
  royalty_bp INTEGER NOT NULL DEFAULT 0 CHECK(royalty_bp BETWEEN 0 AND 10000),
  ticket_minor INTEGER NOT NULL CHECK(ticket_minor>0),       -- a cinema ticket in the seller's currency at signing: prices the statements
  buyer_ticket_minor INTEGER NOT NULL CHECK(buyer_ticket_minor>0),
  expected_units INTEGER NOT NULL CHECK(expected_units>=0),  -- private: the buyer's own forecast
  state TEXT NOT NULL CHECK(state IN('draft','signed','active','used','ended')), -- used: the remake was greenlit
  agreement_version TEXT NOT NULL,
  rule_version_id INTEGER NOT NULL REFERENCES rule_version(id),
  CHECK(starts_at<ends_at),
  CHECK(grantor_id<>grantee_id),
  CHECK((kind='remake') = (language_code IS NOT NULL)),
  CHECK(royalty_bp=0 OR kind IN('music','merchandise')),
  CHECK(state<>'used' OR kind='remake')
);
CREATE INDEX ancillary_grant_by_movie ON ancillary_grant(movie_id,kind,starts_at);
CREATE INDEX ancillary_grant_by_grantee ON ancillary_grant(grantee_id,state);
CREATE INDEX ancillary_grant_by_grantor ON ancillary_grant(grantor_id,state);
CREATE INDEX ancillary_grant_by_state ON ancillary_grant(state,kind,id);

CREATE TABLE ancillary_market(
  grant_id INTEGER NOT NULL REFERENCES ancillary_grant(id),
  market_id INTEGER NOT NULL REFERENCES market(id),
  PRIMARY KEY(grant_id,market_id)
) WITHOUT ROWID;

-- A grant is written as a draft with its territory and then signed.
CREATE TRIGGER ancillary_grant_insert_draft BEFORE INSERT ON ancillary_grant WHEN NEW.state<>'draft'
BEGIN SELECT RAISE(ABORT,'insert the grant as a draft first'); END;
CREATE TRIGGER ancillary_grant_needs_scope BEFORE UPDATE OF state ON ancillary_grant
WHEN OLD.state='draft' AND NEW.state='signed' AND
  (SELECT count(*) FROM ancillary_market WHERE grant_id=OLD.id) NOT BETWEEN
    (CASE WHEN NEW.kind='remake' THEN 0 ELSE 1 END) AND (CASE NEW.kind WHEN 'remake' THEN 0 WHEN 'satellite' THEN 1 ELSE 1000000 END)
BEGIN SELECT RAISE(ABORT,'the territory does not fit this kind of right'); END;
CREATE TRIGGER ancillary_grant_no_overlap BEFORE UPDATE OF state ON ancillary_grant
WHEN OLD.state='draft' AND NEW.state='signed' AND EXISTS(
  SELECT 1 FROM ancillary_grant g
  WHERE g.movie_id=NEW.movie_id AND g.id<>NEW.id AND g.state<>'draft' AND g.kind=NEW.kind
    AND g.starts_at<NEW.ends_at AND NEW.starts_at<g.ends_at
    AND (g.language_code=NEW.language_code OR
         EXISTS(SELECT 1 FROM ancillary_market a JOIN ancillary_market b ON b.market_id=a.market_id WHERE a.grant_id=g.id AND b.grant_id=NEW.id)))
BEGIN SELECT RAISE(ABORT,'overlapping rights grant'); END;
CREATE TRIGGER ancillary_grant_states BEFORE UPDATE OF state ON ancillary_grant
WHEN NEW.state<>OLD.state AND NOT (
  (OLD.state='draft' AND NEW.state='signed') OR (OLD.state='signed' AND NEW.state='active') OR
  (OLD.state='active' AND NEW.state='ended') OR (OLD.state='active' AND NEW.state='used'))
BEGIN SELECT RAISE(ABORT,'invalid rights grant state change'); END;
CREATE TRIGGER ancillary_grant_immutable BEFORE UPDATE ON ancillary_grant
WHEN OLD.state<>'draft' AND (
  NEW.talk_id<>OLD.talk_id OR NEW.offer_id<>OLD.offer_id OR NEW.movie_id<>OLD.movie_id OR NEW.kind<>OLD.kind OR NEW.grantor_id<>OLD.grantor_id OR
  NEW.grantee_id<>OLD.grantee_id OR NEW.language_code IS NOT OLD.language_code OR NEW.starts_at<>OLD.starts_at OR NEW.ends_at<>OLD.ends_at OR
  NEW.signed_at<>OLD.signed_at OR NEW.currency_code<>OLD.currency_code OR NEW.fee_minor<>OLD.fee_minor OR NEW.buyer_currency<>OLD.buyer_currency OR
  NEW.buyer_fee_minor<>OLD.buyer_fee_minor OR NEW.royalty_bp<>OLD.royalty_bp OR NEW.ticket_minor<>OLD.ticket_minor OR
  NEW.buyer_ticket_minor<>OLD.buyer_ticket_minor OR NEW.expected_units<>OLD.expected_units OR NEW.agreement_version<>OLD.agreement_version OR
  NEW.rule_version_id<>OLD.rule_version_id)
BEGIN SELECT RAISE(ABORT,'signed rights grants are immutable'); END;
CREATE TRIGGER ancillary_grant_no_delete BEFORE DELETE ON ancillary_grant WHEN OLD.state<>'draft'
BEGIN SELECT RAISE(ABORT,'signed rights grants are immutable'); END;
CREATE TRIGGER ancillary_market_frozen_insert BEFORE INSERT ON ancillary_market
WHEN (SELECT state FROM ancillary_grant WHERE id=NEW.grant_id)<>'draft'
BEGIN SELECT RAISE(ABORT,'the territory of a signed grant is immutable'); END;
CREATE TRIGGER ancillary_market_frozen_update BEFORE UPDATE ON ancillary_market
BEGIN SELECT RAISE(ABORT,'the territory of a signed grant is immutable'); END;
CREATE TRIGGER ancillary_market_frozen_delete BEFORE DELETE ON ancillary_market
WHEN (SELECT state FROM ancillary_grant WHERE id=OLD.grant_id)<>'draft'
BEGIN SELECT RAISE(ABORT,'the territory of a signed grant is immutable'); END;

-- Fees are fixed in both currencies when the rights are signed. A royalty is
-- added, already paid, by the statement that earned it.
CREATE TABLE ancillary_payment(
  id INTEGER PRIMARY KEY,
  grant_id INTEGER NOT NULL REFERENCES ancillary_grant(id),
  kind TEXT NOT NULL CHECK(kind IN('fee','royalty')),
  ordinal INTEGER NOT NULL CHECK(ordinal>=1),
  due_at INTEGER NOT NULL,
  amount_minor INTEGER NOT NULL CHECK(amount_minor>0),
  buyer_minor INTEGER NOT NULL CHECK(buyer_minor>0),
  state TEXT NOT NULL CHECK(state IN('scheduled','paid')),
  paid_at INTEGER,
  source_key TEXT NOT NULL UNIQUE,
  CHECK((state='paid') = (paid_at IS NOT NULL)),
  UNIQUE(grant_id,kind,ordinal)
);
CREATE INDEX ancillary_payment_due ON ancillary_payment(state,due_at);
CREATE TRIGGER ancillary_payment_fixed BEFORE UPDATE ON ancillary_payment
WHEN OLD.state='paid' OR NEW.amount_minor<>OLD.amount_minor OR NEW.buyer_minor<>OLD.buyer_minor OR NEW.due_at<>OLD.due_at
  OR NEW.grant_id<>OLD.grant_id OR NEW.kind<>OLD.kind OR NEW.ordinal<>OLD.ordinal
BEGIN SELECT RAISE(ABORT,'rights payments are fixed'); END;
CREATE TRIGGER ancillary_payment_no_delete BEFORE DELETE ON ancillary_payment
BEGIN SELECT RAISE(ABORT,'rights payments are fixed'); END;

-- ------------------------------------------------------------ results

-- Running totals of an active television, music or merchandise grant.
CREATE TABLE ancillary_performance(
  grant_id INTEGER PRIMARY KEY REFERENCES ancillary_grant(id),
  appeal INTEGER NOT NULL CHECK(appeal BETWEEN 0 AND 10000), -- hidden: how good the soundtrack or the products are; television: the film
  units INTEGER NOT NULL DEFAULT 0 CHECK(units>=0),          -- viewers, albums or products
  receipts_minor INTEGER NOT NULL DEFAULT 0 CHECK(receipts_minor>=0), -- the buyer's receipts, in the seller's currency
  royalty_minor INTEGER NOT NULL DEFAULT 0 CHECK(royalty_minor>=0),   -- earned, first against the advance
  paid_minor INTEGER NOT NULL DEFAULT 0 CHECK(paid_minor>=0),         -- royalties paid on top of the advance
  reported_until INTEGER NOT NULL
);

CREATE TABLE ancillary_statement(
  grant_id INTEGER NOT NULL REFERENCES ancillary_performance(grant_id),
  period_start INTEGER NOT NULL,
  period_end INTEGER NOT NULL,
  units INTEGER NOT NULL CHECK(units>=0),
  receipts_minor INTEGER NOT NULL CHECK(receipts_minor>=0),
  royalty_minor INTEGER NOT NULL CHECK(royalty_minor>=0 AND royalty_minor<=receipts_minor),
  paid_minor INTEGER NOT NULL CHECK(paid_minor>=0 AND paid_minor<=royalty_minor),
  CHECK(period_start<period_end),
  PRIMARY KEY(grant_id,period_start)
) WITHOUT ROWID;
CREATE TRIGGER ancillary_statement_immutable BEFORE UPDATE ON ancillary_statement
BEGIN SELECT RAISE(ABORT,'royalty statements are immutable'); END;
CREATE TRIGGER ancillary_statement_no_delete BEFORE DELETE ON ancillary_statement
BEGIN SELECT RAISE(ABORT,'royalty statements are immutable'); END;

CREATE TABLE tv_airing(
  grant_id INTEGER NOT NULL REFERENCES ancillary_performance(grant_id),
  ordinal INTEGER NOT NULL CHECK(ordinal>=1),
  aired_at INTEGER NOT NULL,
  viewers INTEGER NOT NULL CHECK(viewers>=0),
  rating_bp INTEGER NOT NULL CHECK(rating_bp BETWEEN 0 AND 10000), -- of the people the network reaches
  PRIMARY KEY(grant_id,ordinal)
) WITHOUT ROWID;
CREATE INDEX tv_airing_by_time ON tv_airing(aired_at);
CREATE TRIGGER tv_airing_immutable BEFORE UPDATE ON tv_airing
BEGIN SELECT RAISE(ABORT,'television ratings are immutable'); END;
CREATE TRIGGER tv_airing_no_delete BEFORE DELETE ON tv_airing
BEGIN SELECT RAISE(ABORT,'television ratings are immutable'); END;

-- A project made from another studio's film. The original keeps its owner,
-- credits and records.
CREATE TABLE remake_project(
  project_id INTEGER PRIMARY KEY REFERENCES project(id),
  grant_id INTEGER NOT NULL REFERENCES ancillary_grant(id),
  source_movie_id INTEGER NOT NULL REFERENCES movie(id),
  created_at INTEGER NOT NULL
);
CREATE INDEX remake_project_by_grant ON remake_project(grant_id);
CREATE INDEX remake_project_by_source ON remake_project(source_movie_id);
CREATE TRIGGER remake_project_fixed BEFORE UPDATE ON remake_project
BEGIN SELECT RAISE(ABORT,'the source of a remake is fixed'); END;
