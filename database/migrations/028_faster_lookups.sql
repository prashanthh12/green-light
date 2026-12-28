-- T7.12 (ADR 0037): ways to find rows without reading a whole table. Nothing in the world changes with them.

-- What a film has still to pay. Few commitments are open, while the settled ones grow with every year.
CREATE INDEX commitment_open_by_project ON commitment(project_id) WHERE status='open' AND project_id IS NOT NULL;

-- The event of one festival edition or one television deal.
CREATE INDEX scheduled_event_by_subject ON scheduled_event(kind,subject_id);

-- The chains that show something now, of all that ever did.
CREATE INDEX exhibition_agreement_showing ON exhibition_agreement(circuit_id,run_id) WHERE status='active';

-- A page of the news in its own order, and how many there are of a kind, without the articles themselves.
CREATE INDEX news_item_front ON news_item(published_at,weight,company_id,reliability,topic);
